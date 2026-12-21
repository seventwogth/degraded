"""PAL SP. Change only the next recorded field and measure what reaches the first."""
import argparse
import base64
import csv
import filecmp
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

import numpy as np

H, FIELD, RATE = 1536, 480000, 24000000
W = 1248
OFFSETS = (-23.52, 0, 12, 23.52, 35.28, 49)


def signal(black, stripes, *, edge=None):
    """Keep the PAL timing and bursts. Both recordings have the same grey field 1."""
    x = black.copy().reshape(625, H)
    for i in [*range(22, 310), *range(335, 623)]:
        j = np.arange(768 if i == 22 else 0, 480 if i == 622 else W)
        y = .35
        if stripes and i >= 335:
            bar = (j*6)//W if edge is None else 3*(j >= edge(i))
            carrier = 2*np.pi*4433618.75*(H*i+252+j)/RATE
            y = (.35 + .07*(-1.)**bar + .16*(-1.)**(bar//2)*np.sin(carrier)
                 + .12*(-1.)**(bar+i)*np.cos(carrier))
        x[i, 252+j] = y
    return x.ravel()


def surface(path):
    data = path.read_bytes()
    assert data[:8] == b"DGVHS\0\1\0"
    rate, field, count, lines, blanks = struct.unpack_from("<IIQQQ", data, 8)
    assert (rate, field, count, lines) == (RATE, FIELD, 2*FIELD, 576)
    assert blanks == count-576*W+1536
    offset = 80+40*lines+4*blanks
    return np.frombuffer(data, offset=offset, dtype="<i2").reshape(count, 4)


def check_carriers(points):
    # Constant .35 V on the first track. Read phase increments directly
    # from the magnetic image, independently of the C discriminator.
    a = points[100*H+350:100*H+1350].astype(float)
    fm = a[:, 0]+1j*a[:, 1]
    hz = np.angle(fm[1:]*fm[:-1].conj()).mean()*RATE/(2*np.pi)
    np.testing.assert_allclose(hz, 4450000, rtol=0, atol=.5)
    # The second track carries a constant colour within the first stripe.
    # Remove the low carrier and inspect rotation from line to line.
    n = np.arange(355, 385)[:, None]*H+252+np.arange(75, 135)
    c = points[n, 2]+1j*points[n, 3]
    low = 626953.125
    observed = np.angle(c[:, 1:]*c[:, :-1].conj()).mean()*RATE/(2*np.pi)
    np.testing.assert_allclose(observed, low, rtol=0, atol=200)
    base = (c*np.exp(-2j*np.pi*low*n/RATE)).mean(axis=1)
    rotation = np.angle(base[1:]*base[:-1].conj(), deg=True)
    np.testing.assert_allclose(rotation, -90, atol=.1)
    print(f"Grey FM {hz:.2f} Hz, colour {observed:.2f} Hz, rotation {rotation.mean():.4f} deg/H")


def check_side(points, rows, shift):
    # Project the translation onto the scan. Integrate each carrier over
    # the overlapping strip with the signed azimuth response of the head.
    direction = np.sqrt((23.39/50)**2-.049**2)
    delta = FIELD-direction*RATE/4850
    track = 0 if shift >= 0 else 1
    other = 1 if not track else -1
    target = rows[track*288+6:track*288+280:17]
    outside = rows[(1-track)*288:(2-track)*288]
    assert not outside["side_overlap"].any() and not outside["side_rf"].any()
    fraction = max(0, 1-abs(49-abs(shift))/47.04)
    np.testing.assert_allclose(target["side_overlap"], fraction, atol=1e-9)
    if not fraction:
        assert not rows["side_delta"].any()
        np.testing.assert_array_equal(rows["main_rf"], rows["mixed_rf"])
        return
    assert np.all(target["side_delta"] == other)
    distance = other*delta
    nodes = np.arange(-1, 3)
    u = distance-np.floor(distance)
    weights = [np.prod((u-nodes[nodes != i])/(i-nodes[nodes != i])) for i in nodes]
    idx = target["sample"].astype(int)[:, None]+252+int(np.floor(distance))+np.arange(W)
    samples = sum(w*points[idx+i] for w, i in zip(weights, nodes, strict=True))/16384
    for hz, channel, key in [(4400000, 0, "side_rf"), (626953.125, 2, "side_chroma")]:
        cycles = hz/4850000
        gain = fraction*np.exp(-2*np.pi*.006*cycles)*np.sinc(cycles*47.04*fraction*np.tan(np.deg2rad(12)))
        power = (samples[:, :, channel:channel+2]**2).sum(axis=2).mean(axis=1)
        np.testing.assert_allclose(target[key], abs(gain)*np.sqrt(power), rtol=0, atol=1e-9)


def publish_tape(tape, out):
    target = out/tape.name
    try:
        with target.open("xb") as dest, tape.open("rb") as src:
            shutil.copyfileobj(src, dest)
    except FileExistsError:
        if not filecmp.cmp(tape, target, shallow=False):
            raise FileExistsError(f"{target} contains a different recording. Choose a new --out.")


def run_study(exe, root, out):
    def run(name, *flags):
        folder = root/name
        subprocess.run([exe, "--out", folder, "--pal03", *map(str, flags)],
                       stdout=subprocess.DEVNULL, check=True)
        return folder

    fixture = run("black", "black")
    black = np.fromfile(fixture/"cvbs.f32", dtype="<f4", count=2*FIELD)
    shutil.rmtree(fixture)
    recordings = []
    for bars, name in enumerate(("grey", "bars")):
        src, tape = root/"source.f32", root/(name+".dgv")
        signal(black, bars).tofile(src)
        first = run(name, "replay", "--input", src, "--vhs", "sp", "--vhs-save", tape)
        src.unlink()
        recordings.append((tape, surface(tape), first))
    a, b = [r[1] for r in recordings]
    np.testing.assert_array_equal(a[:FIELD], b[:FIELD])
    assert np.any(a[FIELD:] != b[FIELD:])
    check_carriers(b)

    results = []
    for offset in OFFSETS:
        takes = []
        for j, (path, points, first) in enumerate(recordings):
            folder = run(f"read-{offset}-{j}", "tape", "--input", path, "--tracking-um", offset, "--block", 31)
            if not offset:
                for filename in ("playback.f32", "vhs.csv", "fields.png"):
                    assert (folder/filename).read_bytes() == (first/filename).read_bytes()
            rows = np.genfromtxt(folder/"vhs.csv", delimiter=",", names=True)
            check_side(points, rows, offset)
            assert not np.any(rows["drop_length"]) and not np.any(rows["scar_length"])
            wave = np.fromfile(folder/"playback.f32", "<f4", count=FIELD)
            png = base64.b64encode((folder/"fields.png").read_bytes()).decode("ascii") if out else None
            takes.append((wave, rows[:288], png))
            shutil.rmtree(folder)
        wave, rows, picture = takes[1]
        ref, control, grey = takes[0]
        np.testing.assert_array_equal(rows["main_rf"], control["main_rf"])
        diff = wave.astype(float)-ref
        # Same interior window on both passes. Do not include head switching or half lines.
        region = diff[:H*300].reshape(-1, H)[32:, 252+64:252+W-64]
        rms = 1000*np.sqrt(np.mean(region**2))
        if offset <= 0:
            np.testing.assert_array_equal(wave, ref)
        else:
            assert rms > .1
        mid = rows[10:278]
        levels = [np.sqrt(np.mean(mid[k]**2)) for k in ("main_rf", "side_rf", "side_chroma")]
        print(f"{offset:+6.2f} um  main {levels[0]:.6f}  neighbour {levels[1]:.6f}  "
              f"chroma {levels[2]:.6f}  difference {rms:.4f} mV")
        results.append(dict(offset=offset, main=levels[0], adjacent=levels[1], chroma=levels[2],
                            difference=rms, bars=picture, grey=grey))
    if out:
        out.mkdir(parents=True, exist_ok=True)
        for tape, _, _ in recordings:
            publish_tape(tape, out)
        with (out/"measurements.csv").open("w", newline="") as f:
            w = csv.writer(f)
            w.writerow(("offset_um", "main_rf", "side_rf", "side_chroma", "difference_mv"))
            for row in results:
                w.writerow([row[k] for k in ("offset", "main", "adjacent", "chroma", "difference")])
        template = Path(__file__).with_name("crosstalk.html").read_text(encoding="utf-8")
        (out/"index.html").write_text(template.replace("/* DATA */", json.dumps(results, allow_nan=False)),
                                      encoding="utf-8")
        print(out/"index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/crosstalk"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run_study(args.exe.resolve(), Path(tmp), None if args.check else args.out)


if __name__ == "__main__":
    main()
