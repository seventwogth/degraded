"""PAL SP. Test a two-line chroma comb on bars and a moving edge."""
import argparse
import base64
import csv
from io import BytesIO
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from crosstalk import FIELD, H, W, publish_tape, signal, surface

OFFSET = 23.52
# Project one PAL track advance onto the scan, as in the pickup experiment.
STEP = FIELD-np.sqrt((23.39/50)**2-.049**2)*24e6/4850
LINES = round(STEP/H)  # 311 lines and ~1.85 samples
SCENES = ("bars", "diagonal")


def edge(row):
    return W//2+4*(row-479)


def rms(x, axis=None):
    return np.sqrt(np.mean(x**2, axis=axis))


def crop(folder, second=False):
    # Align the two fields by physical position on the tape. The second
    # image is a separate read of track 2, not a decoded crosstalk signal.
    top = 112+LINES-335+288 if second else 112-22
    buf = BytesIO()
    with Image.open(folder/"fields.png") as image:
        image.crop((312, top, 936, top+112)).save(buf, format="PNG")
    return base64.b64encode(buf.getvalue()).decode("ascii")


def edit_copy(tape, name, start, stop, chroma):
    # Synthetic controls only. Keep all timing, FM and magnetic amplitudes
    # in the other band identical, even across a coloured edge.
    payload = bytearray(tape.read_bytes())
    points = np.frombuffer(payload, "<i2", offset=len(payload)-2*FIELD*8).reshape(-1, 4)
    points[start:stop, 2:] = chroma
    dest = tape.with_name(name+".dgv")
    dest.write_bytes(payload)
    return dest


def check_delay(read, tape, reference):
    # Inject a single line into the first track. The delayed tap should
    # appear once at n+2, with no feedback at n+4 or across the field cut.
    row = 130
    start = row*H+252
    phase = 2*np.pi*626953.125*(start+np.arange(W))/24e6
    impulse = np.rint(3000*np.column_stack((np.cos(phase), np.sin(phase))))
    pulse = edit_copy(tape, "pulse", start, start+W, impulse)
    delta = []
    for enabled in (False, True):
        wave, _, _ = read(pulse, enabled)
        difference = wave-reference[enabled]
        changed = np.flatnonzero(np.any(difference, axis=1))
        np.testing.assert_array_equal(changed, [row, row+2] if enabled else [row])
        delta.append(difference)
    np.testing.assert_allclose(delta[1][row], delta[0][row]*.5, atol=1e-7, rtol=0)
    assert .4 < rms(delta[1][row+2])/rms(delta[0][row]) < .6

    # Reverse tracking. Head 2 now sees a flat patch of colour on track 1.
    # The relative rotation changes sign, but it is still 180 degrees in 2H.
    span = 16*H
    n = np.arange(span)
    phase = 2*np.pi*626953.125*(start+n)/24e6
    flat = np.rint(3000*np.column_stack((np.cos(phase), np.sin(phase))))
    flat[n % H >= W] = 0
    patch = edit_copy(tape, "patch", start, start+span, flat)
    _, trace, _ = read(patch, True, -OFFSET)
    i = 288+row+LINES-335
    other = trace[i+3:i+15]
    assert np.all(other["side_delta"] == -1)
    assert rms(other["chroma_out"]) < .15*rms(other["chroma_in"])


def measure(wave, grey, muted, boundary):
    region = np.s_[32:300, 252+64:252+W-64]
    # The grey comparison includes FM. The muted comparison isolates the
    # neighbouring chroma at identical RF, gain, timing and player noise.
    total = 1000*rms(wave[region]-grey[region])
    difference = 1000*(wave-muted)
    colour = rms(difference[region])
    rows = np.arange(64, 268)[:, None]
    x = np.arange(-80, 80)
    aligned = difference[rows, 252+boundary(rows+LINES)+x]
    near = rms(aligned[:, (x >= -12) & (x < 12)])
    far = rms(aligned[:, (x < -48) | (x >= 48)])
    profile = rms(aligned.reshape(len(rows), -1, 4), axis=(0, 2))
    return dict(total=total, colour=colour, near=near, far=far, profile=profile.tolist())


def study(exe, root, out):
    def run(name, *flags):
        folder = root/name
        subprocess.run([exe, "--out", folder, "--pal03", *flags],
                       stdout=subprocess.DEVNULL, check=True)
        return folder

    def read(tape, enabled, offset=OFFSET):
        flags = ["--chroma-2h", "--block", "31"] if enabled else []
        folder = run(tape.stem+("-2h" if enabled else "-raw"), "tape", "--input", tape,
                     "--tracking-um", str(offset), *flags)
        wave = np.fromfile(folder/"playback.f32", "<f4").reshape(625, H).astype(float)
        rows = np.genfromtxt(folder/"vhs.csv", names=True, delimiter=",")
        return wave, rows, folder

    fixture = run("black", "black")
    black = np.fromfile(fixture/"cvbs.f32", "<f4", count=2*FIELD)
    tapes = {}
    for name in ("grey", *SCENES):
        source, tape = root/"source.f32", root/(name+".dgv")
        signal(black, name != "grey", edge=edge if name == "diagonal" else None).tofile(source)
        run("write-"+name, "replay", "--input", source, "--vhs-save", tape)
        source.unlink()
        tapes[name] = tape
    grey = [read(tapes["grey"], on)[0] for on in (False, True)]
    check_delay(read, tapes["grey"], grey)

    results = {}
    for name in SCENES:
        tape = tapes[name]
        np.testing.assert_array_equal(surface(tape)[:FIELD], surface(tapes["grey"])[:FIELD])
        muted = edit_copy(tape, name+"-muted", FIELD, 2*FIELD, 0)
        runs = []
        for enabled in (False, True):
            wave, rows, folder = read(tape, enabled)
            control, silent, _ = read(muted, enabled)
            np.testing.assert_array_equal(rows["mixed_rf"], silent["mixed_rf"])
            np.testing.assert_array_equal(wave[:, :252], control[:, :252])
            np.testing.assert_array_equal(wave[:, 252+W:], control[:, 252+W:])
            boundary = edge if name == "diagonal" else lambda row: W//2
            m = measure(wave, grey[enabled], control, boundary)
            m["wanted"] = 1000*rms((wave-control)[345:613, 252+64:252+W-64])
            if not enabled:
                raw = rows
                if out:
                    m["source"] = crop(folder, second=True)
            else:
                for key in raw.dtype.names:
                    np.testing.assert_array_equal(raw[key], rows[key])
                assert np.all(rows["comb_samples"][10:278] == W)
                # On the second track the pattern is the desired colour.
                useful = rows[298:566]
                ratio = rms(useful["chroma_out"])/rms(useful["chroma_in"])
                assert .98 < ratio < 1.01
            if out:
                m["image"] = crop(folder)
            runs.append(m)
            print(name, "2H" if enabled else "off", *(f"{k}={m[k]:.4f}" for k in
                                                      ("total", "colour", "near", "far", "wanted")))
        before, after = runs
        assert 50 < before["colour"] < 90
        assert after["total"] < .15*before["total"]
        assert after["far"] < .1*before["far"]
        assert .98 < after["wanted"]/before["wanted"] < 1.01
        if name == "diagonal":
            assert after["near"] > 3*after["far"]
            assert after["profile"][20] > before["profile"][20]
        else:
            assert after["near"] < .1*before["near"]
        results[name] = runs

    if out:
        out.mkdir(parents=True, exist_ok=True)
        for tape in tapes.values():
            publish_tape(tape, out)
        with (out/"measurements.csv").open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(("pattern", "chroma_2h", "cvbs_mv", "colour_mv", "near_mv", "far_mv", "wanted_mv"))
            for name, runs in results.items():
                for enabled, m in enumerate(runs):
                    writer.writerow([name, enabled, m["total"], m["colour"], m["near"], m["far"], m["wanted"]])
        with (out/"profile.csv").open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(("pattern", "first_sample", "last_sample", "before_mv", "after_mv"))
            for name, (before, after) in results.items():
                for i, x in enumerate(range(-80, 80, 4)):
                    writer.writerow([name, x, x+3, before["profile"][i], after["profile"][i]])
        page = Path(__file__).with_name("comb.html").read_text(encoding="utf-8")
        (out/"index.html").write_text(page.replace("/* DATA */", json.dumps(results, allow_nan=False)),
                                      encoding="utf-8")
        print(out/"index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/comb"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        study(args.exe.resolve(), Path(tmp), None if args.check else args.out)


if __name__ == "__main__":
    main()
