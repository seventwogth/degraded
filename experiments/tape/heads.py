"""TAPE-02. Measure signed replay losses on a single track with different heads."""
import argparse
import csv
from pathlib import Path

import numpy as np

from player import save_audio, save_page
from study import NOMINAL, SPEED, phrase, render

FREQ = np.array([1000, 5000, 10000, 15000, 20000])
# Effective gap, spacing, width in micrometres and relative azimuth in degrees.
HEADS = {
    "ideal": (0, 0, 600, 0),
    "gap": (1, 0, 600, 0),
    "spacing": (0, 0.5, 600, 0),
    "azimuth": (0, 0, 600, 0.2),
    "near": (0, 0.26, 600, 0),
    "combined": (1, 0.5, 600, 0.2),
}


def reference(head, hz, speed=SPEED):
    gap, spacing, width, azimuth = head
    spatial = hz/(speed*1000)
    skew = width*np.tan(np.deg2rad(azimuth))
    return np.sinc(spatial*gap)*np.sinc(spatial*skew)*np.exp(-2*np.pi*spacing*spatial)


def levels(samples, rate, hz):
    # Middle half second. The complete number of cycles allows a rectangular window.
    clip = samples[rate//4:3*rate//4].astype(float)
    spectrum = np.fft.rfft(clip)
    return spectrum[hz//2] * (2j / len(clip))


def db(gain):
    return 20*np.log10(abs(gain))


def check_heads(exe, rate):
    t = np.arange(rate)/rate
    x = sum(0.12*np.sin(2*np.pi*f*t) for f in FREQ)
    heads = list(HEADS.values())
    passes = render(exe, x, rate, [NOMINAL]*len(heads), heads=heads)
    np.testing.assert_array_equal(passes[0], x.astype("<f4"))
    original = levels(passes[0], rate, FREQ)
    rows = []
    for (name, head), samples in zip(HEADS.items(), passes, strict=True):
        if samples.size != x.size:
            raise ValueError("playback duration changed")
        gain = levels(samples, rate, FREQ)/original
        target = reference(head, FREQ)
        np.testing.assert_allclose(gain, target, rtol=0, atol=1e-6)
        np.testing.assert_allclose(db(gain), db(target), rtol=0, atol=1e-4)
        print(f"{rate:6} Hz   {name:9}   {db(gain).round(4)} dB")
        for f, measured, expected in zip(FREQ, gain, target, strict=True):
            rows.append((rate, name, f, SPEED*1000/f, measured.real, measured.imag,
                         db(measured), db(expected)))
    return rows


def check_null(exe):
    # Set both the gap length and the skew, separately, to one 10 kHz wavelength.
    rate = 96000
    wavelength = SPEED*1000/10000
    angle = np.rad2deg(np.arctan(wavelength/600))
    heads = [(wavelength, 0, 600, 0), (0, 0, 600, angle), (0, 0, 600, -angle)]
    freq = np.array([5000, 10000, 15000])
    t = np.arange(rate)/rate
    x = sum(0.25*np.sin(2*np.pi*f*t) for f in freq)
    for samples in render(exe, x, rate, [NOMINAL]*len(heads), heads=heads):
        gain = levels(samples, rate, freq)/levels(x, rate, freq)
        np.testing.assert_allclose(gain, [2/np.pi, 0, -2/(3*np.pi)], atol=1e-6, rtol=0)
    print("Gap and both azimuth signs: null at 10 kHz, inverted at 15 kHz.")


def check_motion(exe):
    rate = 192000
    t = np.arange(rate)/rate
    x = 0.5*np.sin(2*np.pi*10000*t)
    head = HEADS["combined"]
    fast = (SPEED*2, 0, 0, 0, 0)
    # Two paths to a 20 kHz output. Only changing the recording speed alters wavelength.
    slow = (SPEED/2, 0, 0, 0, 0)
    outputs = []
    for record, play in ((NOMINAL, fast), (slow, NOMINAL)):
        ideal, read = render(exe, x, rate, [play, play], record=record, heads=[None, head])
        # Both passes last half a second, with one quarter second used for measurement.
        sl = slice(rate//8, 3*rate//8)
        pilot = np.exp(-2j*np.pi*20000*t[sl])
        base = np.mean(ideal[sl]*pilot)
        np.testing.assert_allclose(base, -0.25j, atol=1e-6)
        gain = np.mean(read[sl]*pilot)/base
        np.testing.assert_allclose(gain, reference(head, 10000, record[0]), atol=1e-6)
        outputs.append(db(gain))
    print(f"Same 20 kHz output, different wavelengths: {outputs[0]:.4f}, {outputs[1]:.4f} dB")

    # A spatially pure 20 kHz-equivalent wave even under heavy motor modulation.
    # Both interpolation steps must preserve the level near the top of the band.
    for rate in (48000, 96000, 192000):
        t = np.arange(rate)/rate
        omega = 2*np.pi*4
        u = t + 0.03*(1-np.cos(omega*t))/omega
        signal = 0.5*np.sin(2*np.pi*20000*u)
        deck = (SPEED, 3, 4, 0, 0)
        gap = HEADS["gap"]
        (read,) = render(exe, signal, rate, [deck], record=deck, heads=[gap])
        middle = slice(rate//4, 3*rate//4)
        target = signal[middle]*reference(gap, 20000)
        actual = read[middle].astype(float)
        np.testing.assert_allclose(actual, target, atol=4e-6, rtol=0)
        error = db(np.linalg.norm(actual)/np.linalg.norm(target))
        np.testing.assert_allclose(error, 0, atol=1e-4)
        print(f"{rate:6} Hz   20 kHz, modulated record and playback, error {error:.7f} dB")


def bright_phrase(rate):
    # Add short, repeatable cymbal attacks so the 5–15 kHz region is audible.
    track = phrase(rate).astype(float)
    rng = np.random.default_rng(72)
    t = np.arange(rate//4)/rate
    hz = np.fft.rfftfreq(t.size, 1/rate)
    envelope = (1-np.exp(-2000*t))*np.exp(-28*t)
    band = np.minimum(1, (hz/6500)**2)*np.clip((18000-hz)/4000, 0, 1)
    for beat in range(32):
        start = round((beat*2.25/8 + 0.035)*rate)
        noise = np.fft.irfft(band*np.fft.rfft(rng.standard_normal(t.size)))
        track[start:start+t.size] += (0.22 if beat%4 == 2 else 0.12)*envelope*noise
    return (track*(0.8/np.max(abs(track)))).astype("<f4")


def listen(exe, out, rows):
    rate = 48000
    passes = render(exe, bright_phrase(rate), rate, [NOMINAL]*len(HEADS), heads=HEADS.values())
    tracks = {}
    for (name, head), samples in zip(HEADS.items(), passes, strict=True):
        tracks[name] = {
            "wav": save_audio(out, name, samples),
            "curve": db(reference(head, np.linspace(0, 20000, 201))).round(5).tolist(),
            "measured": [row[6] for row in rows if row[0] == rate and row[1] == name],
        }
    save_page(out, "heads.html", tracks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded_tape"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/heads"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    exe = args.exe.resolve()
    rows = check_heads(exe, 48000) + check_heads(exe, 96000)
    check_null(exe)
    check_motion(exe)
    if not args.check:
        args.out.mkdir(exist_ok=True, parents=True)
        with (args.out / "measurements.csv").open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(("rate_hz", "head", "frequency_hz", "wavelength_um",
                             "gain_real", "gain_imag", "measured_db", "expected_db"))
            writer.writerows(rows)
        listen(exe, args.out, rows)


if __name__ == "__main__":
    main()
