"""TAPE-04. Compare the same high-frequency loss on either side of a decoder."""
import argparse
import csv
from pathlib import Path

import numpy as np

from heads import bright_phrase, db, reference
from player import save_audio, save_page
from study import NOMINAL, SPEED, render

HEAD = (0, 1, 600, 0)  # 1 µm of spacing, no gap or azimuth error
DECODE = ("--nr", "decode")
FILTER = ("--nr", "filter")
NOISE = ("--amp-noise", 19, .002)
TAPE = (72, .003)
RATE = 48000


def check_eq(exe):
    rows = []
    for rate in (48000, 96000, 192000):
        hz = np.array([315, 1000, 10000])
        t = np.arange(rate*5//4)/rate
        x = sum(.04*np.sin(2*np.pi*f*t) for f in hz)
        signals = render(exe, x, rate, [NOMINAL]*3,
                         circuits=[("--emf",), ("--eq", 70), ("--eq", 120)])
        z = np.exp(-2j*np.pi*hz/rate)
        emf = -.00318*rate*(1-z)
        s = 2*rate*(1-z)/(1+z)
        observed = []
        for us, y in zip((0, 70, 120), signals, strict=True):
            gain = np.fft.rfft(y[-rate:].astype(float))[hz]/np.fft.rfft(x[-rate:])[hz]
            expected = emf if not us else -emf*(1+s*us*1e-6)/(1+s*.00318)
            np.testing.assert_allclose(gain, expected, rtol=2e-6, atol=2e-6)
            observed.append(gain)
        ratio = db(observed[2]/observed[1])
        target = db((1+2j*np.pi*hz*.000120)/(1+2j*np.pi*hz*.000070))
        rows.extend(zip([rate]*3, hz, ratio, target, strict=True))
        print(f"{rate} Hz, 120 vs 70 us: {ratio.round(5)} dB")
        if rate == 192000:
            np.testing.assert_allclose(ratio, target, atol=.004, rtol=0)

    # For a fixed spatial pattern the derivative doubles at twice the speed.
    t = np.arange(RATE)/RATE
    a, b = render(exe, np.sin(2*np.pi*315*t), RATE, [NOMINAL, (2*SPEED, 0, 0, 0, 0)],
                  circuits=[("--emf",)]*2)
    np.testing.assert_allclose(db(np.std(b)/np.std(a)), 6.0206, atol=.005)
    return rows


def check_noise(exe):
    t = np.arange(RATE)/RATE
    fast = (2*SPEED, 0, 0, 0, 0)
    a, b, c = render(exe, t*0, RATE, [NOMINAL, fast, NOMINAL], tape_noise=TAPE)
    np.testing.assert_array_equal(a, c)
    np.testing.assert_array_equal(a[::2], b)
    np.testing.assert_allclose(np.std(a), TAPE[1]/np.sqrt(3), rtol=.015)
    plain, quick, other, decoded = render(exe, t*0, RATE, [NOMINAL, fast, NOMINAL, NOMINAL],
        circuits=[NOISE, NOISE, ("--amp-noise", 20, .002), NOISE+DECODE])
    np.testing.assert_array_equal(plain[:quick.size], quick)
    assert abs(np.corrcoef(plain, other)[0, 1]) < .02
    np.testing.assert_allclose(decoded, plain*.1, atol=3e-11)
    print("Silent channel, decoder noise reduction: %.3f dB" % db(np.std(plain)/np.std(decoded)))

    # At comparable levels the dynamic filter should open for a loud treble tone.
    ratios = []
    for amp in (.001, .12):
        x = amp*np.sin(2*np.pi*10000*t)
        y, = render(exe, x, RATE, [NOMINAL], circuits=[FILTER])
        ratios.append(db(np.std(y[RATE//2:])/np.std(x[RATE//2:])))
    assert ratios[0] < -12 and ratios[1] > -1
    print("10 kHz dynamic filter, quiet and loud: %.3f / %.3f dB" % tuple(ratios))


def variants(exe, x):
    # The two filters are identical spatial convolutions at nominal speed.
    # In the second path the decoded waveform is the input to that convolution.
    matched, before = render(exe, x, RATE, [NOMINAL]*2, encode=True,
                             heads=[None, HEAD], circuits=[DECODE, DECODE])
    after, = render(exe, matched, RATE, [NOMINAL], heads=[HEAD])
    noisy, filtered = render(exe, x, RATE, [NOMINAL]*2, tape_noise=TAPE,
                             circuits=[NOISE, NOISE+FILTER])
    pair, = render(exe, x, RATE, [NOMINAL], tape_noise=TAPE, encode=True,
                   circuits=[NOISE+DECODE])
    np.testing.assert_array_equal(matched, x.astype("<f4"))
    return dict(matched=matched, before=before, after=after, noisy=noisy, pair=pair,
                filtered=filtered)


def check_detector(exe):
    t = np.arange(2*RATE)/RATE
    # Keep the pilot above the 0.1 decoder gain floor even with spacing loss.
    levels = np.array([.006, .07])
    high = (t>=.5) & (t<1.2)
    x = levels[0]*np.sin(2*np.pi*500*t) + levels[1]*high*np.sin(2*np.pi*10000*t)
    runs = variants(exe, x)
    curves = {}
    rows = []
    for name, signal in runs.items():
        # 20 ms bins, no internal detector traces. Both tones have whole cycles.
        windows = signal.astype(float).reshape(100, -1)
        y = 2*np.abs(np.fft.rfft(windows)[:, [10, 200]])/windows.shape[1]
        curves[name] = db(y[:, 0]/levels[0])
        for i, pair in enumerate(y):
            rows.append((name, (i+.5)*.02, *pair, curves[name][i]))
        print(f"{name:8} 500 Hz: before {curves[name][19]:+.3f}, "
              f"during {curves[name][54]:+.3f}, after {curves[name][95]:+.3f} dB")
    gain = reference(HEAD, np.array([500, 10000]))
    # In steady state the detector sees the RMS of both attenuated tones.
    extra = db(np.linalg.norm(gain*levels)/np.linalg.norm(levels))
    np.testing.assert_allclose(curves["after"][[19, 54, 95]], db(gain[0]), atol=.002)
    np.testing.assert_allclose(curves["before"][[19, 95]], 2*db(gain[0]), atol=.02)
    np.testing.assert_allclose(curves["before"][54]-curves["after"][54], extra, atol=.08)
    np.testing.assert_allclose(curves["matched"], 0, atol=1e-5)
    return curves, rows


def listen(exe, out, curves):
    t = np.arange(10*RATE)/RATE
    x = .026*bright_phrase(RATE)
    # Short cymbal swells give the detector a repeatable high-band cue.
    rng = np.random.default_rng(72)
    hz = np.fft.rfftfreq(len(t), 1/RATE)
    bright = np.fft.irfft(np.fft.rfft(rng.standard_normal(len(t)))*np.exp(-((hz-9000)/2500)**2))
    bright *= .095/np.max(abs(bright))
    for start in (1, 3.25, 5.5, 7.75):
        s = np.clip((t-start)/.55, 0, 1)
        x += bright*np.sin(np.pi*s)**2
    tracks = {}
    for name, audio in variants(exe, x).items():
        tracks[name] = dict(wav=save_audio(out, name, 7*audio),
                            curve=curves[name].round(4).tolist())
    save_page(out, "noise.html", tracks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded_tape"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/noise"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    exe = args.exe.resolve()
    eq = check_eq(exe)
    check_noise(exe)
    curves, rows = check_detector(exe)
    if not args.check:
        args.out.mkdir(parents=True, exist_ok=True)
        for name, header, data in [
            ("eq", "rate_hz frequency_hz measured_db analog_db", eq),
            ("detector", "mode seconds peak_500 peak_10000 change_500_db", rows)]:
            with (args.out/f"{name}.csv").open("w", newline="") as f:
                writer = csv.writer(f)
                writer.writerow(header.split())
                writer.writerows(data)
        listen(exe, args.out, curves)


if __name__ == "__main__":
    main()
