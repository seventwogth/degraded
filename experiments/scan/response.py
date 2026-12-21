"""Measure a single, isolated, stationary echo against a simultaneous dry channel."""
import argparse
import json
from pathlib import Path

import numpy as np

from scan import RATE, read_wav, write_wav

N = 2 * RATE
BAND = slice(2 * 40, 2 * 12000 + 1)


def stimulus(folder):
    # Four identical periods. The first allows the delay to fill.
    bins = np.zeros(N // 2 + 1, complex)
    rng = np.random.default_rng(42)
    bins[BAND] = np.exp(2j * np.pi * rng.random(len(bins[BAND])))
    period = np.fft.irfft(bins)
    path = folder / "probe.wav"
    write_wav(path, np.tile(.25 * period / max(abs(period)), 4))
    # Verify against PCM16 with a common latency, reversed polarity, and
    # a two-tap filter in the wet path. Delay is measured from dry to wet.
    dry = np.pad(read_wav(path), (97, 0))[:4*N]
    wet = np.pad(-.5 * dry - .1 * np.roll(dry, 1), (9600, 0))[:4*N]
    summary, h, impulse = estimate(dry, wet)
    f = np.fft.rfftfreq(N, 1 / RATE)[BAND]
    target = (-.5 - .1 * np.exp(-2j*np.pi*f/RATE)) * np.exp(-2j*np.pi*f*.2)
    assert summary["lag_samples"] == 9600 and impulse[9600] < 0
    assert np.max(abs(h - target)) < 1e-6


def estimate(dry, wet):
    def periods(wave):
        if len(wave) != 4*N or np.max(np.abs(wave)) >= 32767 / 32768:
            raise ValueError("Expected 8 seconds without full-scale samples")
        return np.fft.rfft(wave[N:].astype(float).reshape(3, N))[:, BAND]

    x, y = periods(dry), periods(wet)
    if np.min(abs(x)) < .01 * np.median(abs(x)) or np.min(abs(x)) == 0 or not y.any():
        raise ValueError("Missing probe band or silent response")
    # Narrow-band dropouts must not make the averaging denominator vanish.
    power = np.sum(abs(x)**2, axis=0)
    h = np.sum(y * x.conj(), axis=0) / power
    residual = np.linalg.norm(y - h*x) / np.linalg.norm(y)
    spectrum = np.zeros(N // 2 + 1, complex)
    spectrum[BAND] = h
    impulse = np.fft.irfft(spectrum)
    peak = int(np.argmax(abs(impulse)))
    lag = peak - N if peak >= N//2 else peak
    return {"lag_samples": lag, "ms": lag * 1000 / RATE, "peak": float(impulse[peak]),
            "relative_residual": float(residual)}, h, impulse


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dry", type=Path)
    parser.add_argument("wet", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    info, transfer, ir = estimate(read_wav(args.dry), read_wav(args.wet))
    args.output.mkdir(parents=True, exist_ok=False)
    np.savetxt(args.output / "response.csv", np.column_stack([
        np.fft.rfftfreq(N, 1/RATE)[BAND], transfer.real, transfer.imag]),
        delimiter=",", header="Hz,real,imag", comments="")
    np.save(args.output / "impulse.npy", ir)
    (args.output / "peak.json").write_text(json.dumps(info, indent=2) + "\n")
    print(info)
