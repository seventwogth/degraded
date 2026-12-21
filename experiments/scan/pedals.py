"""Audio effects on a slow scan. Compare automatic reception and a diagnostic clock."""
import argparse
import csv
import json
from pathlib import Path
import shutil
import tempfile

import numpy as np
from PIL import Image

from scan import RATE, read_wav, receive, transmit, write_wav
from response import stimulus
from scope import diode, harmonics
from study import chart, reference_gray, source

MS = RATE // 1000
SYNC = (100 + np.arange(120) * 176) * MS
PIXELS = SYNC[:, None] + (14 + np.arange(160)) * MS + MS // 2


def save_table(path, rows):
    with path.open("x", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def clip(chip, x, factor):
    if factor == 1:
        return diode(chip, x, RATE)
    # Symmetric interpolation and decimation, compensated group delay.
    t = np.arange(-32 * factor, 32 * factor + 1) / factor
    kernel = .875 * np.sinc(.875 * t) * np.kaiser(len(t), 9)
    kernel /= kernel.sum()
    high = np.zeros(len(x) * factor)
    high[::factor] = x
    v = diode(chip, np.convolve(high, kernel * factor, "same"), RATE * factor)
    return np.convolve(v, kernel, "same")[::factor]


def mix(x, delay, amount):
    # Keep the entire echo, including the tail. Unit gain for constant input.
    return (np.pad(x, (0, delay)) + amount * np.pad(x, (delay, 0))) / (1 + amount)


def probes(chip, folder):
    # Use a whole number of periods in the analysis window, after settling.
    n = np.arange(RATE // 4)
    x = 2 * np.sin(2 * np.pi * 2300 * n / RATE)
    outputs = {k: clip(chip, x, k) for k in (1, 2, 4, 8, 16)}
    window = slice(2400, 9600)
    ref = outputs[16][window]
    errors = []
    for k, v in outputs.items():
        ratio = np.linalg.norm(v[window] - ref) / np.linalg.norm(ref)
        errors.append({"factor": k, "relative_rms": ratio})
    save_table(folder / "convergence.csv", errors)
    assert errors[2]["relative_rms"] < .001 < errors[0]["relative_rms"]
    # A second check independent of the time integrator: DC and small signal.
    q, b = 1.752 * .02586, 2 * 2200 * 2.52e-9
    steady = diode(chip, np.ones(4800), RATE)[-1]
    assert abs(steady + b * np.sinh(steady/q) - 1) < 1e-6
    small = diode(chip, .001 * np.sin(2 * np.pi * n / 24), RATE)
    theory = 1 / np.hypot(1 + b/q, 2 * RATE * 2200e-8 * np.tan(np.pi / 24))
    assert abs(harmonics(small[window], 24)[0] * 1000 - theory) < 1e-5
    wave = np.column_stack([np.arange(480) / RATE, x[2400:2880],
                            *(v[2400:2880] for v in outputs.values())])
    np.savetxt(folder / "wave.csv", wave, delimiter=",", comments="",
               header="s,input_V,1x_V,2x_V,4x_V,8x_V,16x_V")
    spectra = []
    for name, v in {"input": x, **outputs}.items():
        ft = np.abs(np.fft.rfft(v[window])) * (2 / len(ref))
        for i, peak in enumerate(ft):
            spectra.append({"case": name, "Hz": i * RATE / len(ref), "Vpk": peak})
    save_table(folder / "spectra.csv", spectra)
    # Unlike a 10 ms sync, these constant tones overlap their own echoes.
    levels = []
    for f in (1200, 1760, 1800, 1500 + 96 * 800 / 255):
        tone = np.sin(2 * np.pi * f * n / RATE)
        for d in (600, 601):
            v = mix(tone, d, 1)
            # Estimate the peak amplitude even for a non-integer cycle count.
            phase = 2 * np.pi * f * n[window] / RATE
            basis = np.column_stack([np.sin(phase), np.cos(phase)])
            amplitude = np.linalg.norm(np.linalg.lstsq(basis, v[window], rcond=None)[0])
            predicted = abs(np.cos(np.pi * f * d / RATE))
            assert abs(amplitude - predicted) < 1e-10
            levels.append({"Hz": f, "samples": d, "predicted": predicted, "observed": amplitude})
    save_table(folder / "tones.csv", levels)


def diagnostic(wave, offset):
    # Known transmit times ONLY for this separate probe. Reconstruct the
    # quadrature samples in NumPy, using complete windows around the raster.
    win = np.blackman(81) * np.exp(-2j * np.pi * 1900 * np.arange(-40, 41) / RATE)
    frames = np.lib.stride_tricks.sliding_window_view(wave, 81)[::4]
    z = np.einsum("ij,j->i", frames, win)
    hz = np.angle(z[1:] * z[:-1].conj()) * RATE / (8 * np.pi)
    valid = abs(z[1:]) > .08 * abs(z).max()
    # First phase difference spans centres 40,44. Pixel centres lie halfway
    # between two successive estimates. The first sample here is at t=42.
    j = (PIXELS + offset - 42) // 4
    lost = ~(valid[j] & valid[j+1])
    value = np.where(lost, 0, (hz[j] + hz[j+1]) / 2)
    image = np.clip(np.floor((value - 1500) * (255/800) + .5), 0, 255).astype(np.uint8)
    # Examine the middle 8 ms of each true sync, prior to edge selection.
    centers = (SYNC[:, None] + offset + 5 * MS - 42) // 4 + np.arange(-47, 49)
    mid = hz[centers]
    low = valid & (hz > 1000) & (hz < 1380)
    # Audit the two tests before edge refinement in src/scan.c. The search
    # windows here are for scoring only. No timing is passed to the receiver.
    starts, stops = np.flatnonzero(np.diff(np.r_[False, low, False])).reshape(-1, 2).T
    edges = stops[abs((stops-starts)*4 - 10*MS) <= .18 * 10*MS]
    ends = SYNC + offset + 10*MS
    edges = edges[np.any(abs(edges[:, None]*4 + 42 - ends) <= 2*MS, axis=1)]
    center = edges - 5 * MS // 4
    passed = abs(hz[center] - 1200) <= 72
    median = np.median(hz[center[:, None] + np.arange(-24, 25)], axis=1)
    return image, {"clock_missing": int(lost.sum()), "sync_contiguous": int(low[centers].all(axis=1).sum()),
                   "duration_ok": len(edges), "midpoint_ok": int(passed.sum()),
                   "median_ok": int((abs(median - 1200) <= 72).sum()),
                   "sync_error_p95_Hz": float(np.percentile(abs(mid - 1200), 95))}


def dc_signal(ref):
    lines = np.zeros((120, 176))
    lines[:, :10] = -.3
    lines[:, 14:174] = ref / 255
    return np.r_[np.zeros(100), lines.ravel(), np.full(10, -.3), np.zeros(100)].repeat(MS)


def highpass(x):
    # Exact RC step response for a piecewise constant 1 ms input.
    pole = np.exp(-2 * np.pi * 40 / 1000)
    base = 0.
    y = np.empty_like(x)
    decay = pole ** (np.arange(MS) / MS)
    for j, level in enumerate(x[::MS]):
        y[j*MS:(j+1)*MS] = (level - base) * decay
        base = level + pole * (base - level)
    return y


def repeats(x):
    # Six discrete returns. Keep the tail, with the same fixed gain at every pixel.
    weights = .82 ** np.arange(7)
    y = np.zeros(len(x) + 6 * 9600)
    for i, w in enumerate(weights):
        start = i * 9600
        y[start:start+len(x)] += w * x
    return y / weights.sum()


def cases(chip, dc, fm):
    yield "direct", dc, fm, 0
    yield "wet200", np.pad(dc, (9600, 0)), np.pad(fm, (9600, 0)), 9600
    for delay in (600, 8448, 9600):
        for amount in (.04, .05, .5, 1):
            key = f"echo-{delay}-{round(100*amount)}"
            yield key, mix(dc, delay, amount), mix(fm, delay, amount), 0
    yield "repeats", repeats(dc), repeats(fm), 0
    noise = np.random.default_rng(42).normal(0, .065, len(fm))
    yield "noise", dc + noise/.6, fm + noise, 0
    # Reuse the very same noise. Fixed headroom avoids clipping in PCM16.
    strong = noise * (.30 / .065)
    yield "static", dc + strong/.6, .4 * (fm + strong), 0
    for peak in (1, 2):
        yield f"clip{peak}", clip(chip, dc * peak, 4) / peak, clip(chip, fm * (peak/.6), 4), 0


def measure(args, folder, photo, *, control=False):
    saved = args.wav if control else None
    folder.mkdir(parents=True, exist_ok=False)
    ref = np.asarray(photo)[:, :, 0].astype(float)
    photo.save(folder / "source.png")
    direct = folder / "direct.wav"
    if saved:
        shutil.copyfile(saved, direct)
    else:
        transmit(args.scan, "gray", photo, direct)
    fm = read_wav(direct).astype(float)
    if saved and (fm.shape != (21330 * MS,) or np.max(abs(fm - reference_gray(0))) >= 1 / 32768):
        raise ValueError("Expected the unmodified SSTV-01 gray control chart")
    dc = dc_signal(ref)

    def measure_frame(key, x):
        Image.fromarray(x).save(folder / (key + ".png"))
        return round(float(abs(x - ref).mean()), 4)

    def amplitude(key, x):
        return measure_frame("dc-" + key, np.clip(np.rint(x * 255), 0, 255).astype(np.uint8))

    filtered = highpass(dc)[PIXELS]
    results = {}
    for key, baseband, sound, lag in cases(args.diode, dc, fm):
        wav = folder / (key + ".wav")
        if key != "direct":
            write_wav(wav, sound)
        probe, stats = diagnostic(read_wav(wav), lag)
        x = baseband[PIXELS]
        stats.update(dc_mae=amplitude(key, x), clock_mae=measure_frame("clock-" + key, probe))
        if control:
            stats.update(dc_128=float(255 * x[26:46, 4:-4].mean()),
                         dc_grid=float(255 * (x[50:70, 5:-4:2] - x[50:70, 4:-4:2]).mean() / 160))
        for prefix, receiver in (("", args.scan), ("median-", args.median)):
            image = folder / (prefix + key + ".png")
            frame, trace = receive(receiver, "gray", wav, image, allow_unlock=True)
            if frame is None:
                continue
            y = frame[:, :, 0].astype(float)
            stats[prefix + "mae"] = round(float(abs(y - ref).mean()), 4)
            stats[prefix + "missing"] = int(trace["missing"].sum())
            stats[prefix + "hits"] = int(trace["detected"].sum())
            if control and not prefix:
                stats.update(first=float(trace["sync_end_sample"][0]),
                             fm_128=float(y[26:46, 4:-4].mean()),
                             fm_grid=float((y[50:70, 5:-4:2] - y[50:70, 4:-4:2]).mean() / 160))
        results[key] = stats
        print(folder.name, key, stats.get("mae"), stats.get("median-mae"), stats["clock_mae"],
              flush=True)
    # This high-pass control applies only to the unmodulated voltage.
    results["highpass"] = {"dc_mae": amplitude("highpass", filtered)}
    if control:
        results["highpass"]["dc_128"] = float(255 * filtered[26:46, 4:-4].mean())
    (folder / "measurements.json").write_text(json.dumps(results, indent=2) + "\n")
    return results


def study(args, folder):
    results = measure(args, folder, chart(), control=True)
    stimulus(folder)
    probes(args.diode, folder)
    assert results["direct"]["dc_mae"] == 0 and results["direct"]["mae"] < 2
    assert results["wet200"]["first"] - results["direct"]["first"] == 9600
    assert results["wet200"]["mae"] == results["direct"]["mae"]
    dc = dc_signal(np.asarray(chart())[:, :, 0].astype(float))
    assert np.array_equal(dc[PIXELS[:-1, :-24]], np.pad(dc, (9600, 0))[PIXELS[1:, 24:]])
    assert results["clip2"]["dc_mae"] > results["clip1"]["dc_mae"] > 20
    assert results["clip2"]["hits"] == 120 and results["clip2"]["mae"] < 3
    assert results["echo-8448-50"]["hits"] == 120
    assert results["echo-8448-100"]["missing"] > 400
    assert results["static"]["clock_mae"] > results["noise"]["clock_mae"]
    assert results["repeats"]["clock_mae"] > results["echo-9600-100"]["clock_mae"]
    assert len(read_wav(folder / "repeats.wav")) == len(dc) + 6 * 9600
    assert results["echo-600-5"]["clock_mae"] < 4 and "mae" not in results["echo-600-5"]
    filtered = highpass(dc)[PIXELS]
    # The left edge still contains a transient. Check its decay from 4.5 to 24.5 ms.
    assert np.isclose(filtered[30, 24] / filtered[30, 4], np.exp(-2*np.pi*40*.020))
    assert abs(filtered[30, 80]) < 1e-8
    for d in (600, 9600):
        weak = results[f"echo-{d}-5"]
        assert "mae" not in weak and weak["duration_ok"] == weak["median-hits"] == 120
        assert weak["midpoint_ok"] < 90 and weak["median-mae"] < 3.2
        assert "median-mae" not in results[f"echo-{d}-100"]
    if not args.check:
        picture = source("gray", args.image).convert("L").convert("RGB")
        other = measure(args, folder / "photo", picture)
        template = Path(__file__).with_name("pedals.html").read_text()
        (folder / "index.html").write_text(template.replace("/* DATA */", json.dumps([results, other])))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scan", type=Path)
    parser.add_argument("diode", type=Path)
    parser.add_argument("median", type=Path)
    parser.add_argument("--wav", type=Path)
    parser.add_argument("--image", type=Path)
    dest = parser.add_mutually_exclusive_group()
    dest.add_argument("--check", action="store_true")
    dest.add_argument("--out", type=Path, default=Path("degraded-out/pedals"))
    args = parser.parse_args()
    args.scan, args.diode = args.scan.resolve(), args.diode.resolve()
    args.median = args.median.resolve()
    if args.check:
        with tempfile.TemporaryDirectory() as scratch:
            study(args, Path(scratch) / "pedals")
    else:
        study(args, args.out)


if __name__ == "__main__":
    main()
