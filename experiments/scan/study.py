"""Reproducible audio cassette and slow-scan TV experiment."""
import argparse
import csv
import filecmp
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from scan import CORRECTION, RATE, SIZE, fit, read_wav, receive, transmit, write_wav

SPEED = 47.625
STEADY = (SPEED, 0, 0, 0, 0)
FAST = (SPEED * 1.01, 0, 0, 0, 0)
WOW = (SPEED * 1.01, .65, .8, .15, 7.58)
HERE = Path(__file__).resolve().parent
PASSES = ("direct", "steady", "fast", "wow", "damaged", "rewind")


def chart():
    a = np.full((120, 160), 128, np.uint8)
    a[:24] = np.arange(8).repeat(20) * 36
    a[48:72, ::2], a[48:72, 1::2] = 48, 208
    a[72:] = np.where(np.arange(160)[None, :] < np.arange(48)[:, None] + 48, 16, 240)
    return Image.fromarray(a).convert("RGB")


def source(mode, path):
    if path:
        with Image.open(path) as image:
            return fit(image, mode)
    with Image.open(HERE.parent / "studio" / "deck.jpg") as sheet:
        return fit(sheet.crop((48, 188, 640, 632)), mode)


def marks(mode):
    # Locations are chosen once at record speed. No marks enter the receiver.
    header, line, sync = (.100, .176, .010) if mode == "gray" else (.910, .446446, .004862)
    h = SIZE[mode][1]

    def mm(y):
        return (header + y * line) * SPEED

    crease = int(.30 * h)
    erase = int(.55 * h)
    return {"drop": [mm(crease) + .5 * sync * SPEED, 1.25 * line * SPEED, 1],
            "patch": [mm(int(.77 * h) + .50), .60 * line * SPEED, 1],
            "erase": [mm(erase - .35), 1.75 * line * SPEED, 3, 16]}


def cassette(tape, mode, folder, scratch):
    damage = marks(mode)
    (folder / "marks.json").write_text(json.dumps(damage, indent=2) + "\n")
    original = scratch / "original.f32"
    read_wav(folder / "direct.wav").tofile(original)

    def play(name, drive):
        return ["--play", scratch / (name + ".f32"), *drive, "--amp-noise", 22, .002]

    def run(*args):
        subprocess.run([tape, *map(str, args)], check=True)

    record = [original, RATE, "--write", .9, 2, 8]
    noise = ["--tape-noise", 42, .001]
    run(*record, *noise, *play("steady", STEADY), *play("fast", FAST), *play("wow", WOW))
    start, *erase = damage["erase"]
    saved = folder / "damaged.dgt"
    run(*record, "--at", start, "--erase-mm", *erase, "--drop", *damage["drop"],
        "--drop", *damage["patch"], *noise, "--save", saved, *play("damaged", WOW))
    run("--load", saved, *play("repeat", WOW), *play("rewind", STEADY))
    if not filecmp.cmp(scratch / "damaged.f32", scratch / "repeat.f32", shallow=False):
        raise ValueError("Playback changed after loading the saved cassette")
    for name in ("steady", "fast", "wow", "damaged", "rewind"):
        write_wav(folder / (name + ".wav"), np.fromfile(scratch / (name + ".f32"), "<f4"))
    return damage


def metrics(rgb, ref, trace):
    return {"mae": round(float(np.abs(rgb.astype(float) - ref).mean()), 4),
            "speed": round(float(trace["speed_ratio"].mean()), 7),
            "inferred": np.flatnonzero(trace["detected"] == 0).tolist(),
            "missing": int(trace["missing"].sum())}


def reference_gray(offset):
    # Construct a separate schedule in whole milliseconds, then integrate in NumPy.
    lines = np.full((120, 176), 1500.0)
    lines[:, :10] = 1200
    lines[:, 14:174] += np.asarray(chart())[:, :, 0].astype(float) * (800 / 255)
    hz = np.r_[np.full(100, 1900), lines.ravel(), np.full(10, 1200), np.full(100, 1500)]
    cycles = np.cumsum((hz.repeat(48) + offset) / RATE)
    return .6 * np.sin(2 * np.pi * np.r_[0, cycles[:-1]])


def calibrate(scan, folder, frames):
    # The 128 patch avoids both clipping and bandwidth-sensitive edges.
    patch = np.s_[26:46, 4:-4, 0]
    direct = frames["direct-both"][patch].mean()
    shift = frames["fast-time"][patch].mean() - direct
    corrected = frames["fast-both"][patch].mean() - direct
    predicted = .01 * (1500 + 800 * 128 / 255) * 255 / 800
    print(f"128, +1%: predicted {predicted:.3f}, observed {shift:.3f}, corrected {corrected:.3f}")
    assert abs(shift - predicted) < .2 and abs(corrected) < .2
    signal = read_wav(folder / "direct.wav")
    max_error = np.max(np.abs(signal - reference_gray(0)))
    assert max_error < 1 / 32768
    # Same gray shift near 1900 Hz as a 1% speed error, no timing change.
    write_wav(folder / "offset.wav", reference_gray(19))
    offset, trace = receive(scan, "gray", folder / "offset.wav", folder / "offset.png")
    residual = offset[patch].mean() - direct
    print(f"Additive 19 Hz: observed {residual:.3f}, max waveform error {max_error:.7f}")
    assert abs(trace["speed_ratio"].mean() - 1) < .0001 and abs(residual - 6) < .2
    (folder / "levels.json").write_text(json.dumps({
        "predicted": float(predicted), "fast_time": float(shift), "fast_both": float(corrected),
        "offset_both": float(residual), "waveform_max": float(max_error)}, indent=2) + "\n")
    rng = np.random.default_rng(42)
    write_wav(folder / "noise.wav", signal + rng.normal(0, .035, signal.shape))
    with (folder / "windows.csv").open("w", newline="") as f:
        table = csv.writer(f)
        table.writerow(["samples", "gray_std", "stripe_contrast"])
        values = []
        for window in (65, 81, 113, 145):
            rgb, _ = receive(scan, "gray", folder / "noise.wav", folder / f"noise-{window}.png",
                             window=window)
            stripes = rgb[50:70, 4:-4, 0]
            contrast = (stripes[:, 1::2].mean() - stripes[:, ::2].mean()) / 160
            values.append((window, rgb[patch].std(), contrast))
            table.writerow(values[-1])
        print("window, sigma, contrast", np.round(values, 4).tolist())
        assert values[-1][1] < values[0][1] and values[-1][2] < values[0][2] * .7


def check_timing(mode, folder, control):
    # Compare the recovered times with distance travelled, only AFTER decoding.
    times = {}
    with (folder / "timing.csv").open("w", newline="") as f:
        table = csv.writer(f)
        table.writerow(["pass", "row", "detected", "error_record_samples"])
        for name in PASSES:
            trace = np.genfromtxt(folder / f"{name}-both.csv", names=True, delimiter=",")
            t = trace["sync_end_sample"] / RATE
            times[name] = np.round(t, 6).tolist()
            drive = WOW if name in ("wow", "damaged") else FAST if name == "fast" else STEADY
            pos = t.copy()
            for depth, hz in (drive[1:3], drive[3:5]):
                if depth:
                    omega = 2 * np.pi * hz
                    pos += depth / 100 * (1 - np.cos(omega * t)) / omega
            y = trace["row"]
            nominal = .110 + .176 * y if mode == "gray" else .914862 + .446446 * y
            error = (pos * drive[0] / SPEED - nominal) * RATE
            for row, found, value in zip(y, trace["detected"], error):
                table.writerow([name, int(row), int(found), round(value, 5)])
            if control:
                assert np.max(np.abs(error[trace["detected"] > 0])) < 4
    return times


def study(args, folder):
    folder.mkdir(parents=True, exist_ok=False)
    mode = args.mode
    photo = chart() if args.chart else source(mode, args.image)
    if mode == "gray":
        photo = photo.convert("L").convert("RGB")
    photo.save(folder / "source.png")
    transmit(args.scan, mode, photo, folder / "direct.wav")
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        damage = cassette(args.tape, mode, folder, Path(scratch))
    results, frames = {}, {}
    for name in PASSES:
        for correction in CORRECTION:
            key = f"{name}-{correction}"
            frame, trace = receive(args.scan, mode, folder / (name + ".wav"), folder / (key + ".png"),
                                   correction)
            results[key] = metrics(frame, np.asarray(photo), trace)
            frames[key] = frame
            if correction == "both":
                print(key, results[key], flush=True)
    if args.chart:
        calibrate(args.scan, folder, frames)
        assert results["direct-both"]["mae"] < 7
        assert abs(results["fast-both"]["speed"] - 1.01) < .0001
        assert results["fast-both"]["mae"] < results["fast-tone"]["mae"] / 3
        assert results["damaged-both"]["inferred"] == [36, 66, 67]
        assert results["rewind-both"]["inferred"] == [36, 66, 67]
        assert results["damaged-both"]["missing"] >= 300
        assert results["steady-both"]["missing"] == 0
        assert np.all(frames["rewind-both"][66] == 0)
        assert not np.array_equal(frames["rewind-both"][92], frames["steady-both"][92])
        assert np.array_equal(frames["rewind-both"][96:], frames["steady-both"][96:])
    times = check_timing(mode, folder, args.chart)
    data = {"mode": mode, "size": SIZE[mode], "marks": damage, "results": results, "times": times}
    (folder / "measurements.json").write_text(json.dumps(data, indent=2) + "\n")
    template = (HERE / "gallery.html").read_text(encoding="utf-8")
    (folder / "index.html").write_text(template.replace("/* DATA */", json.dumps(data)), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scan", type=Path)
    parser.add_argument("tape", type=Path)
    parser.add_argument("--mode", choices=SIZE, default="gray")
    parser.add_argument("--out", type=Path)
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--image", type=Path)
    inputs.add_argument("--chart", action="store_true")
    inputs.add_argument("--check", action="store_true")
    args = parser.parse_args()
    args.scan, args.tape = args.scan.resolve(), args.tape.resolve()
    if (args.check or args.chart) and args.mode != "gray":
        parser.error("Control chart uses gray")
    if args.check:
        args.chart = True
        with tempfile.TemporaryDirectory() as folder:
            study(args, Path(folder) / "control")
    else:
        study(args, args.out or Path("degraded-out") / ("scan-chart" if args.chart else "scan-" + args.mode))


if __name__ == "__main__":
    main()
