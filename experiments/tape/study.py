"""TAPE-03. Measure playback from the rendered waveform, without a motor trace."""
import argparse
import csv
import json
from pathlib import Path
import subprocess
import tempfile
import wave

import numpy as np

SPEED = 47.625  # mm/s
NOMINAL = (SPEED, 0, 0, 0, 0)
CARRIER = 3150
WINDOW = 10
WEIGHT = {0.8: 0.5, 4: 1, 20: 0.508}  # Virtins examples 6, 3 and 7
FAST = (SPEED*1.01, 0, 0, 0, 0)
UNSTEADY = (SPEED*1.01, 0.65, 0.8, 0.15, 7.58)
MARK = (3 * SPEED, 0.1 * SPEED, 0.96)  # centre, full width (mm), depth


def render(exe, samples, rate, decks, *, record=NOMINAL, marks=(), heads=None, write=None,
           passes=(), encode=False, tape_noise=None, circuits=None):
    """Write one track and read it on all requested decks in one invocation."""
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "input.f32"
        samples.astype("<f4").tofile(src)
        args = [exe, src, str(rate), "--record", *map(str, record)]
        if encode:
            args.append("--encode")
        if write is not None:
            args.extend(["--write", *map(str, write)])
        for j, (audio, params) in enumerate(passes):
            if audio is None:
                args.extend(["--erase", *map(str, params)])
            else:
                path = Path(tmp) / f"overdub-{j}.f32"
                audio.astype("<f4").tofile(path)
                args.extend(["--overdub", path, *map(str, params)])
        for mark in marks:
            args.extend(["--drop", *map(str, mark)])
        if tape_noise is not None:
            args.extend(["--tape-noise", *map(str, tape_noise)])
        paths = []
        if heads is None:
            heads = [None] * len(decks)
        if circuits is None:
            circuits = [()] * len(decks)
        for i, (drive, head, circuit) in enumerate(zip(decks, heads, circuits, strict=True)):
            paths.append(Path(tmp) / f"{i}.f32")
            args.extend(["--play", paths[-1], *map(str, drive)])
            if head is not None:
                args.extend(["--head", *map(str, head)])
            args.extend(map(str, circuit))
        subprocess.run(args, check=True)
        return [np.fromfile(p, dtype="<f4") for p in paths]


def measure(samples, rate):
    # The carrier, sidebands and modulation all complete whole cycles in 10 s.
    # Leave both track boundaries outside this periodic analysis window.
    start = rate // 4
    n = WINDOW * rate
    x = samples[start:start+n].astype(float)
    if x.size != n:
        raise ValueError("short tape")
    spectrum = np.fft.fft(x)
    spectrum[:(CARRIER-200)*WINDOW] = 0
    spectrum[(CARRIER+200)*WINDOW+1:] = 0
    z = np.fft.ifft(spectrum)
    if not np.all(np.abs(z) > 0.1):  # nominal analytic amplitude is 0.125
        raise ValueError("pilot missing, cannot estimate phase")
    return np.angle(np.roll(z, -1) * np.conj(z)) * (rate / (2*np.pi))


def tone(rate):
    return 0.25 * np.sin((2*np.pi*CARRIER/rate) * np.arange(11*rate))


def check_tones(exe, rate, out):
    cases = [(bias, hz) for bias in (0, 1) for hz in (0, *WEIGHT)]
    decks = []
    for bias, hz in cases:
        ratio = 1 + bias/100
        # Keep deviation at +/-3.15 Hz even when the mean changes.
        modulation = (0.1/ratio, hz) if hz else (0, 0)
        slow, fast = (modulation, (0, 0)) if hz < 6 else ((0, 0), modulation)
        decks.append((SPEED*ratio, *slow, *fast))
    passes = render(exe, tone(rate), rate, decks)
    t = 0.25 + (np.arange(WINDOW*rate) + 0.5)/rate
    rows = []
    for (bias, hz), signal in zip(cases, passes, strict=True):
        # Check the raw waveform too, before limiting the bandwidth for phase recovery.
        seconds = np.arange(rate, 2*rate)/rate
        cycles = CARRIER*(1 + bias/100)*seconds
        if hz:
            cycles += 3.15*(1 - np.cos(2*np.pi*hz*seconds))/(2*np.pi*hz)
        np.testing.assert_allclose(signal[rate:2*rate], 0.25*np.sin(2*np.pi*cycles),
                                   atol=1e-6, rtol=0)
        freq = measure(signal, rate)
        mean = freq.mean()
        delta = 100*(freq - mean)/CARRIER
        rms = np.sqrt(np.mean(delta**2))
        peak = np.percentile(abs(delta), 95)
        weighted = peak * WEIGHT.get(hz, 0)
        target = CARRIER*(1 + bias/100) + 3.15*np.sin(2*np.pi*hz*t)
        error = np.max(abs(freq - target))
        print(f"{rate} Hz  {bias:+d}%  {hz:4.1f} Hz   mean {mean:.5f} Hz   "
              f"RMS {rms:.6f}%   P95 {peak:.6f}%   max error {error:.7f} Hz")
        np.testing.assert_allclose(mean, CARRIER*(1+bias/100), atol=1e-5, rtol=0)
        np.testing.assert_allclose(error, 0, atol=1e-4)
        np.testing.assert_allclose(rms, 0.1/np.sqrt(2) if hz else 0, atol=1e-6)
        np.testing.assert_allclose(peak, 0.1*np.sin(0.95*np.pi/2) if hz else 0, atol=1e-5)
        if hz:
            np.testing.assert_allclose(weighted, {0.8: 0.0499, 4: 0.0997, 20: 0.0506}[hz],
                                       atol=0.00006)
        if out:
            np.save(out / f"frequency-{bias}-{hz}.npy", freq)
        rows.append((rate, bias, hz, mean, rms, peak, weighted, error))
    return rows


def check_recording(exe, rate):
    # Independent inverse of s_record for a single sinusoidal drive, using Newton steps.
    motor = (SPEED, 0.1, 4, 0, 0)
    x = tone(rate)
    nominal, matched = render(exe, x, rate, [NOMINAL, motor], record=motor)
    np.testing.assert_array_equal(matched, x.astype("<f4"))
    t = 0.25 + (np.arange(WINDOW*rate) + 0.5)/rate
    u = t.copy()
    omega = 2*np.pi*4
    for _ in range(3):
        u -= (u + 0.001*(1 - np.cos(omega*u))/omega - t)/(1 + 0.001*np.sin(omega*u))
    expected = CARRIER/(1 + 0.001*np.sin(omega*u))
    np.testing.assert_allclose(measure(nominal, rate), expected, atol=1e-4, rtol=0)
    print("Record modulation recovered, matched drives give identical samples.")


def check_mark(exe, rate):
    # A flat test track isolates loss from pitch. Do not estimate phase in a dropout.
    decks = [NOMINAL, FAST]
    passes = render(exe, np.ones(5*rate), rate, decks, marks=[MARK])
    for deck, signal in zip(decks, passes, strict=True):
        speed = deck[0]
        sec = np.argmin(signal) / rate
        np.testing.assert_allclose(sec*speed, MARK[0], atol=speed/rate, rtol=0)
        np.testing.assert_allclose(signal.min(), 1-MARK[2], atol=1e-6)
        width = np.count_nonzero(signal < 1-MARK[2]/2) * speed/rate
        np.testing.assert_allclose(width, MARK[1]/2, atol=2*speed/rate, rtol=0)
        print(f"{speed:.5f} mm/s   dropout at {sec:.6f} s, {sec*speed:.5f} mm")


def phrase(rate):
    """Original held chords and a sparse upper voice. No pitch modulation."""
    result = np.zeros(10*rate)

    def note(start, midi, level, length):
        i = round(start*rate)
        sound = result[i:i+round(length*rate)]
        t = np.arange(sound.size)/rate
        phase = 2*np.pi * 440 * 2**((midi-69)/12) * t
        envelope = (1-np.exp(-t/0.012))*np.exp(-t/2.4)
        envelope *= np.minimum((sound.size/rate-t)/0.38, 1)
        harmonics = np.sin(phase) + 0.28*np.sin(2*phase) + 0.17*np.sin(3*phase)
        sound += level*envelope*(harmonics + 0.18*np.exp(-4*t)*np.sin(5*phase))

    for bar, chord in enumerate(((38, 57, 64, 65), (34, 53, 57, 62),
                                 (41, 57, 60, 64), (36, 55, 62, 64))):
        for i, key in enumerate(chord):
            note(bar*2.25 + 0.035*i, key, 0.58 if i else 0.76, 2.65)
    for start, key in ((0.35, 76), (1.48, 72), (2.48, 77), (4.02, 76),
                       (4.75, 72), (5.32, 69), (6.94, 67), (7.48, 74)):
        note(start, key, 0.89, 2.45)
    return (0.8*result/np.max(abs(result))).astype("<f4")


def listen(exe, out):
    rate = 48000
    track = phrase(rate)
    decks = [NOMINAL, FAST, UNSTEADY]
    passes = render(exe, track, rate, decks, marks=[MARK])
    data = []
    for name, drive, signal in zip(("source", "deck-a", "deck-b", "deck-b-wow"),
                                   [NOMINAL, *decks], [track, *passes], strict=True):
        if not np.max(abs(signal)) < 1:
            raise ValueError(f"{name} clips")
        with wave.open(str(out / f"{name}.wav"), "wb") as audio:
            audio.setparams((1, 2, rate, signal.size, "NONE", "NONE"))
            audio.writeframes(np.rint(signal*32767).astype("<i2").tobytes())
        # One peak every 5 ms, retaining the time axis of each individual pass.
        peaks = np.maximum.reduceat(abs(signal), np.arange(0, signal.size, rate//200))
        data.append(dict(file=f"{name}.wav", drive=drive, seconds=signal.size/rate,
                         peaks=np.rint(peaks*1000).astype(int).tolist()))
    template = Path(__file__).with_name("listen.html").read_text(encoding="utf-8")
    page = template.replace("/* TRACKS */", json.dumps(data)).replace("/* CENTRE */", str(MARK[0]))
    (out / "index.html").write_text(page, encoding="utf-8")
    print(out / "index.html")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded_tape"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/tape"))
    parser.add_argument("--check", action="store_true", help="run tests without writing results")
    args = parser.parse_args()
    out = None if args.check else args.out
    if out:
        out.mkdir(exist_ok=True, parents=True)
    exe = args.exe.resolve()
    rows = check_tones(exe, 48000, None)
    rows += check_tones(exe, 96000, out)
    check_recording(exe, 96000)
    check_mark(exe, 96000)
    if out:
        with (out / "measurements.csv").open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(("sample_rate_hz", "offset_pct", "modulation_hz", "mean_hz",
                             "rms_pct", "p95_pct", "p95_single_weight_pct", "max_error_hz"))
            writer.writerows(rows)
        listen(exe, out)


if __name__ == "__main__":
    main()
