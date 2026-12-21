"""Compare the isolated diode model to published DAFx25 scope captures."""
import argparse
import csv
from pathlib import Path
import subprocess
import tempfile

import numpy as np


def diode(binary, volts, rate):
    with tempfile.TemporaryDirectory() as folder:
        src, dst = Path(folder) / "src.f32", Path(folder) / "dst.f32"
        np.asarray(volts, "<f4").tofile(src)
        subprocess.run([binary, str(rate), src, dst], check=True)
        return np.fromfile(dst, "<f4").astype(float)


def harmonics(x, period):
    """Peak volts of H1..10 from an integer number of complete cycles."""
    cycle = np.asarray(x, float).reshape(-1, period).mean(axis=0)
    return abs(np.fft.rfft(cycle)[1:11]) * (2 / period)


def analyze(chip, folder):
    for hz in (100, 1000):
        period = 100000 // hz
        for peak in (1, 2):
            name = ("100Hz" if hz == 100 else "1kHz") + f"-{peak}V"
            # 16x the scope clock, with an extra 10 ms for settling.
            phase = np.arange(31000 * 16) * (2 * np.pi / (16 * period))
            reference = diode(chip, peak * np.sin(phase), 1600000)
            prediction = harmonics(reference[16000:], 16 * period)
            for circuit in ("out", "in-T00-L10-D00", "in-T10-L10-D00"):
                path = folder / ("real-diodes-" + circuit) / name / "scope.csv"
                with path.open(encoding="utf-8") as file:
                    for line in file:
                        if line.strip() == "Time (s),Channel 1 (V)":
                            break
                    else:
                        raise ValueError(f"Unknown scope export in {path}")
                    t, x = np.loadtxt(file, delimiter=",", unpack=True)
                if len(x) != 32768 or not np.allclose(np.diff(t), 1e-5, atol=1e-12, rtol=0):
                    raise ValueError(f"Expected 32768 values at 100 kHz in {path}")
                h = harmonics(x[1000:31000], period)
                row = {"circuit": circuit, "Hz": hz, "Vpk_generator": peak,
                       "H1_Vpk": h[0], "H2_dBc": 20 * np.log10(h[1] / h[0]),
                       "H3_dBc": 20 * np.log10(h[2] / h[0]),
                       "THD10_pct": 100 * np.linalg.norm(h[1:]) / h[0]}
                if circuit == "out":
                    row.update(model_H1_Vpk=prediction[0],
                               model_H3_dBc=20 * np.log10(prediction[2] / prediction[0]),
                               model_THD10_pct=100 * np.linalg.norm(prediction[1:]) / prediction[0],
                               H1_error_pct=100 * (prediction[0] / h[0] - 1))
                yield row


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("diode", type=Path)
    parser.add_argument("captures", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    results = list(analyze(args.diode.resolve(), args.captures))
    with args.output.open("x", newline="") as out:
        writer = csv.DictWriter(out, fieldnames=list(results[0]))
        writer.writeheader()
        writer.writerows(results)
