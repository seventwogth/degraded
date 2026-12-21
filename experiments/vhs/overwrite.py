"""PAL SP. Measure what survives an erase pass followed by a fixed weak recording."""
import argparse
import base64
import csv
import json
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np

from crosstalk import FIELD, H, RATE, W, publish_tape, signal, surface

ERASE = (0, .7, .9, 1.1, 1.3, 1.5, 3)
WRITE = .7
DECKS = (("sp", 0, 1), ("worn", 23.52, 7))


def pattern(black, name):
    """Same grey first track. Draw a test signal inside the second field."""
    wave = signal(black, False).reshape(625, H)
    for row in range(335, 623):
        j = np.arange(480 if row == 622 else W)
        x, y = (j-W/2)*384/W, row-479
        luma, u, v = .125, .085, .018
        if name == "sun":
            disk = (x*x+y*y < 112**2) & ((y < 0) | (y % 17 > 2+y/18))
            luma = np.where(disk, .41-.0012*y, luma)
            u = np.where(disk, -.12+.00085*y, u)
            v = np.where(disk, .24+.00065*y, v)
        elif name == "arrows":
            d = x-.74*abs(y)
            arrows = (abs(y) < 87) & ((abs(d+90) < 34) | (abs(d-16) < 34))
            luma = np.where(arrows, .49, luma)
            u = np.where(arrows, .028, u)
            v = np.where(arrows, -.28, v)
        phase = 2*np.pi*4433618.75*(row*H+252+j)/RATE
        wave[row, 252+j] = luma+u*np.sin(phase)+(-1)**row*v*np.cos(phase)
    return wave.ravel()


def switched(peak):
    # Independent of the C relay updates. Two opposite histories still
    # differ only for relays missed by BOTH extreme fields of the sweep.
    c = .2+1.6*(np.arange(24)+.5)/24

    def mass(x):
        z = np.clip(x/.8, -1, 1)
        return (3*z-z**3)/4

    remaining = np.maximum(0, mass(c-peak*31/32)-mass(peak-c))
    return round(65535*(1-remaining.sum()/(2*mass(c).sum())))


def check_layers(tape, peak, old, new):
    # Check both tracks and the actual layer boundaries in the saved v2
    # file. The erased interval between two thresholds needs no waveform.
    data = tape.read_bytes()
    assert data[:8] == b"DGVHS\0\2\0"
    pos = 80+576*40+4*(2*FIELD-576*W+H)
    written, erased = switched(WRITE), switched(peak)
    layers = [(written, new[FIELD:])]
    if written < erased < 65535:
        layers.append((erased, None))
    layers.append((65535, old[FIELD:] if erased < 65535 else np.zeros_like(old[FIELD:])))
    for run in ([(65535, old[:FIELD])], layers):
        assert struct.unpack_from("<QI", data, pos) == (FIELD, len(run))
        pos += 12
        for limit, points in run:
            tag, = struct.unpack_from("<I", data, pos)
            assert tag == limit + (65536 if points is not None else 0)
            pos += 4
            if points is not None:
                end = pos+points.nbytes
                assert data[pos:end] == points.tobytes()
                pos = end
    assert pos == len(data)
    return (65535-max(written, erased))/65535


def difference(a, b, row):
    delta = (a-b).reshape(625, H)[row:row+268, 252+64:252+W-64]
    return 1000*np.sqrt(np.mean(delta**2))


def study(exe, root, out):
    folder = root/"pass"

    def run(*flags):
        subprocess.run([exe, "--out", folder, "--pal03", *map(str, flags)],
                       stdout=subprocess.DEVNULL, check=True)

    def picture():
        return base64.b64encode((folder/"fields.png").read_bytes()).decode("ascii")

    run("black")
    black = np.fromfile(folder/"cvbs.f32", "<f4", count=2*FIELD)
    tapes, points, inputs = {}, {}, {}
    for name in ("sun", "plain", "arrows"):
        src = root/"source.f32"
        pattern(black, name).tofile(src)
        tape = tapes[name] = root/(name+".dgv")
        run("replay", "--input", src, "--vhs-save", tape)
        src.unlink()
        points[name] = surface(tape)
        np.testing.assert_array_equal(points[name][:FIELD], points["sun"][:FIELD])
        if out and name != "plain":
            inputs[name] = picture()

    results = []
    for peak in ERASE:
        # Record once and let both players open the same image in new
        # processes. The control starts without the sun, all else equal.
        edited = {}
        for name in ("sun", "plain"):
            dest = edited[name] = root/f"{name}-{peak}.dgv"
            run("tape", "--input", tapes[name], "--vhs-erase", 20, 20, peak,
                "--vhs-write", tapes["arrows"], 20, 20, 20, WRITE, "--vhs-save", dest)
            remaining = check_layers(dest, peak, points[name], points["arrows"])
            if peak == WRITE:
                assert dest.read_bytes() == (root/f"{name}-0.dgv").read_bytes()
        if peak == 3:
            assert edited["sun"].read_bytes() == edited["plain"].read_bytes()
        readings = []
        for profile, offset, seed in DECKS:
            pair = []
            for name in ("plain", "sun"):
                run("tape", "--input", edited[name], "--vhs", profile,
                    "--tracking-um", offset, "--seed", seed)
                pair.append(np.fromfile(folder/"playback.f32", "<f4").astype(float))
            ref, wave = pair
            if not offset:
                np.testing.assert_array_equal(wave[:FIELD], ref[:FIELD])
            if peak == 3:
                np.testing.assert_array_equal(wave, ref)
            m = dict(direct=difference(wave, ref, 345), adjacent=difference(wave, ref, 32))
            if out:
                m["image"] = picture()
            print(f"{peak:3.1f}  {remaining:7.2%}  {profile:4}  "
                  f"track 2: {m['direct']:8.4f} mV  track 1: {m['adjacent']:8.4f} mV")
            readings.append(m)
        results.append(dict(peak=peak, remaining=remaining, decks=readings))
        if peak == 1.1:
            tapes["example"] = edited["sun"]

    for i, key in ((0, "direct"), (1, "direct"), (1, "adjacent")):
        levels = [r["decks"][i][key] for r in results]
        assert levels[0] == levels[1] and levels[-1] == 0
        assert np.all(np.diff(levels[1:]) < 0)

    if out:
        out.mkdir(parents=True, exist_ok=True)
        for tape in tapes.values():
            publish_tape(tape, out)
        with (out/"measurements.csv").open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(("erase", "write", "old_fraction", "profile", "offset_um", "seed",
                             "second_field_mv", "first_field_mv"))
            for r in results:
                for deck, m in zip(DECKS, r["decks"], strict=True):
                    writer.writerow([r["peak"], WRITE, r["remaining"], *deck, m["direct"], m["adjacent"]])
        data = dict(inputs=inputs, written=switched(WRITE)/65535, runs=results)
        page = Path(__file__).with_name("overwrite.html").read_text(encoding="utf-8")
        (out/"index.html").write_text(page.replace("/* DATA */", json.dumps(data, allow_nan=False)),
                                      encoding="utf-8")
        print(out/"index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/overwrite"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        study(args.exe.resolve(), Path(tmp), None if args.check else args.out)


if __name__ == "__main__":
    main()
