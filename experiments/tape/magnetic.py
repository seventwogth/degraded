"""TAPE-01. Probe individual loops and measure recorded, erased and overwritten tones."""
import argparse
import csv
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from heads import bright_phrase
from player import save_audio, save_page
from study import NOMINAL, render


def probe(exe, field):
    with tempfile.TemporaryDirectory() as tmp:
        src, dst = Path(tmp)/"field.f32", Path(tmp)/"moment.f32"
        np.asarray(field, dtype="<f4").tofile(src)
        subprocess.run([exe, "--field", src, dst], check=True)
        return np.fromfile(dst, dtype="<f4").astype(float)


def relays(field):
    # Independent quadrature with 196608 explicit two-state relays.
    # No switch boundaries or integrated density from the C implementation.
    c = (0.2 + (np.arange(24) + 0.5)*1.6/24)[:, None]
    z = (np.arange(8192) + 0.5)/4096 - 1
    b = 0.8*z
    weights = 1 - z*z
    up, down = b+c, b-c
    state = np.broadcast_to(b < 0, up.shape).copy()
    for h in np.asarray(field, dtype="<f4"):
        state[h >= up] = True
        state[h <= down] = False
        yield 2*np.average(state.mean(axis=0), weights=weights)-1


def erase(peak, cycles):
    j = np.arange(2*cycles)
    return list(peak*(-1.)**j*(1-j/(2*cycles))) + [0.]


def check_memory(exe):
    weak = [0, 0.6, -0.6, 0]
    rows = []
    for peak, cycles in [(p, 16) for p in (0, 0.7, 1.3, 1.8)] + [(3, n) for n in (1, 2, 4, 8, 16, 32)]:
        pair = []
        for sign in (1, -1):
            field = [sign*3, *weak, *erase(peak, cycles)]
            m = probe(exe, field)
            np.testing.assert_allclose(m, list(relays(field)), rtol=0, atol=0.0002)
            pair.append(m[-1])
            rows.append((peak, cycles, sign, m[1], m[4], m[-1]))
        print(f"erase {peak:3.1f} x {cycles:2d}   M+ {pair[0]:+.6f}   M- {pair[1]:+.6f}")
        if peak == 0:
            np.testing.assert_allclose(pair, [0.481747, -0.643687], atol=1e-6)
        if peak == 0.7 and pair[0]-pair[1] < 0.5:
            raise AssertionError("weak erase lost all history")
        if peak == 3:
            np.testing.assert_array_equal(pair[0], pair[1])
            if cycles == 1 and abs(pair[0]) < 0.4:
                raise AssertionError("a single erase cycle should leave residual magnetisation")
            if cycles >= 16:
                np.testing.assert_allclose(pair, 0, atol=0.005)
    # Full loop and closed minor excursions between saturation points.
    fields = np.concatenate([np.linspace(a, b, 101) for a, b in
                             [(0, 3), (3, -3), (-3, 3), (3, -1.4), (-1.4, .8), (.8, -1.4)]])
    moment = probe(exe, fields)
    np.testing.assert_allclose(moment[101:202], -moment[202:303], atol=1e-6)
    np.testing.assert_array_equal(moment[403], moment[-1])
    return rows, fields, moment


def harmonic(samples, rate, hz):
    return 2*abs(np.fft.rfft(samples.astype(float))[hz*len(samples)//rate])/len(samples)


def check_bias(exe):
    rows = []
    rates = (96000, 192000, 384000, 768000)
    for rate in rates:
        t = np.arange(rate//100)/rate
        x = np.sin(2*np.pi*1000*t)
        for gain, bias in ((.4, 0), (.4, 1.5), (.4, 2), (.4, 3), (2, 2), (4, 2)):
            y, = render(exe, x, rate, [NOMINAL], write=(gain, bias, 16))
            fundamental = harmonic(y, rate, 1000)
            percent = 100*harmonic(y, rate, 3000)/fundamental
            rows.append((rate, gain, bias, fundamental, percent, np.mean(y, dtype=float)))
            if rate == rates[-1]:
                print(f"audio {gain:.1f}   bias {bias:.1f}   1 kHz {fundamental:.5f}   H3 {percent:.3f}%")
    values = np.array(rows).reshape(len(rates), -1, 6)
    np.testing.assert_allclose(values[-2, :, 4], values[-1, :, 4], atol=.02, rtol=0)
    np.testing.assert_allclose(values[-2, :, 3], values[-1, :, 3], atol=.0001, rtol=0)
    np.testing.assert_allclose(values[-1, :, 3], [.01472, .39762, .36529, .24654, 1.06303, 1.14231],
                               atol=.0001, rtol=0)
    np.testing.assert_allclose(values[-1, :, 4], [52.46, 2.46, .87, .33, 17.53, 28.59],
                               atol=.04, rtol=0)
    return rows


def check_overdub(exe):
    rate = 192000
    t = np.arange(rate//20)/rate
    old = np.sin(2*np.pi*1000*t)
    new = np.sin(2*np.pi*1700*t)
    rows = []
    for peak in (0, 0.7, 1.3, 1.8, 3):
        passes = [(None, (peak, 16)), (new, (.6, .7, 16))]
        # Compare the same overdub with and without an earlier recording.
        a, = render(exe, old, rate, [NOMINAL], write=(1.6, 2, 16), passes=passes)
        b, = render(exe, old*0, rate, [NOMINAL], write=(1.6, 2, 16), passes=passes)
        residual = harmonic(a-b, rate, 1000)
        current = harmonic(a, rate, 1700)
        rows.append((peak, residual, current))
        print(f"erase {peak:3.1f}   old 1 kHz {residual:.6f}   new 1.7 kHz {current:.6f}")
        if peak == 3:
            np.testing.assert_array_equal(a, b)
    if not (rows[0][1] > rows[2][1] > .1 and rows[-1][2] > .3):
        raise AssertionError("partial erasure or overdub failed")

    # Replaying the remanence on another deck must not move a tape defect.
    head = (1, .5, 600, .2)
    mark = [(0.5, .08, .8)]
    fast = (47.625*2, 0, 0, 0, 0)
    a, b = render(exe, old, rate, [NOMINAL, fast], write=(1.6, 2, 16),
                  passes=passes, heads=[head, head], marks=mark)
    np.testing.assert_allclose(a[::2], b, atol=1e-6)
    return rows


def table(path, names, rows):
    with path.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(names.split())
        writer.writerows(rows)


def old_melody(rate):
    # A high descending figure to help identify the previous recording by ear.
    x = np.zeros(10*rate)
    t = np.arange(round(.28*rate))/rate
    env = (1-np.exp(-t*180))*np.exp(-t*6)*np.minimum(1, (.28-t)*50)
    for i, note in enumerate((88, 84, 81, 76)*7):
        start = round((.18 + i*.34)*rate)
        a = 2*np.pi*440*2**((note-69)/12)*t
        x[start:start+len(t)] = .65*env*(np.sin(a)+.22*np.sin(2*a))
    return x


def listen(exe, out, field, moment):
    rate = 192000
    original = bright_phrase(48000)
    # Periodic interpolation of the 10 s phrase, with no Nyquist component.
    bins = np.fft.rfft(original.astype(float))
    bins[-1] = 0
    x = 4*np.fft.irfft(bins, n=10*rate)
    old = old_melody(rate)
    hz = np.fft.rfftfreq(len(original), 1/48000)
    lowpass = np.clip((22000-hz)/2000, 0, 1)
    lowpass[0] = 0
    levels = np.linspace(-.8, .8, 201)
    tracks = {}
    for name, settings, erase_peak in [
            ("input", None, None), ("unbiased", (1.2, 0, 16), None),
            ("bias", (1.2, 2, 16), None), ("hot", (5, 2, 16), None),
            ("weak", (1.2, .7, 16), 1.3), ("strong", (1.2, .7, 16), 3)]:
        def record(signal, previous):
            if settings is None:
                return signal
            if erase_peak is None:
                return render(exe, signal, rate, [NOMINAL], write=settings)[0]
            passes = [(None, (erase_peak, 16)), (signal, settings)]
            return render(exe, previous, rate, [NOMINAL], write=(1.6, 2, 16), passes=passes)[0]

        read = record(x, old)
        # Common gain and output band for every pass. Retain DC in the CSV tests.
        spectrum = np.fft.rfft(read.astype(float))[:len(hz)]
        audio = .8*np.fft.irfft(spectrum*lowpass/4)
        curve = record(levels, np.ones_like(levels))
        other = levels if erase_peak is None else record(levels, -np.ones_like(levels))
        tracks[name] = dict(wav=save_audio(out, name, audio), curve=curve.tolist(),
                            other=other.tolist())
    tracks["input"]["loop"] = np.column_stack([field, moment]).round(5).tolist()
    save_page(out, "magnetic.html", tracks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", nargs="?", type=Path, default=Path("build/degraded_tape"))
    parser.add_argument("--out", type=Path, default=Path("degraded-out/magnetic"))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    exe = args.exe.resolve()
    memory, field, moment = check_memory(exe)
    bias = check_bias(exe)
    overdub = check_overdub(exe)
    if not args.check:
        out = args.out
        out.mkdir(exist_ok=True, parents=True)
        table(out/"memory.csv", "peak cycles preparation after_pulse after_minor after_erase", memory)
        table(out/"loop.csv", "H M", zip(field, moment, strict=True))
        table(out/"bias.csv", "rate_hz audio_peak bias_peak fundamental h3_percent mean", bias)
        table(out/"overdub.csv", "erase_peak previous_1k_difference new_1k7", overdub)
        listen(exe, out, field, moment)


if __name__ == "__main__":
    main()
