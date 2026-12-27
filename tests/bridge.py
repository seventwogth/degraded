"""Independent passband, delay, stopband and end-of-stream measurements."""
from pathlib import Path
from subprocess import check_call, check_output
import sys
from tempfile import TemporaryDirectory

import numpy as np

probe, exe = sys.argv[1:]


def convert(x, step, den, phases):
    data = " ".join(map(str, x.tolist()))
    cases = "".join(f"{step} {den} {p} {len(x)}\n{data}\n" for p in phases)
    values = np.fromstring(check_output([probe, "--probe"], input=cases, text=True), sep=" ")
    n = (len(x)*den - np.asarray(phases) + step-1)//step
    assert np.all(n == n[0]) and values.size == 2*n.sum()
    return values.reshape(len(phases), n[0], 2)


def response():
    # At unity the zero-phase path is an explicit bypass. Nonzero phases
    # read the impulse earlier by p/64 samples, independently of lookahead.
    x = np.zeros(160)
    x[80] = 1
    phases = np.arange(64)
    impulse = convert(x, 64, 64, phases)
    f = np.r_[np.arange(1, 51)/10, 4.43361875]/24
    for i, name in enumerate(("sinc", "cubic")):
        h = impulse[:, :, i]
        np.testing.assert_allclose(h.sum(axis=1), 1, atol=1e-12)
        spec = h @ np.exp(-2j*np.pi*np.outer(np.arange(len(x))-80, f))
        spec *= np.exp(-2j*np.pi*np.outer(phases/64, f))
        error = abs(20*np.log10(abs(spec))).max()
        phase = abs(np.angle(spec, deg=True)).max()
        # Slope of residual phase on the uniform 0.1 MHz grid.
        delay = abs(np.diff(np.angle(spec[:, :-1]), axis=1)).max()/(2*np.pi*.1/24)
        print(f"{name}: {error:.6f} dB, {phase:.6f} deg, {delay:.6f} sample delay error")
        if name == "sinc":
            assert error < .05 and phase < 1
            assert np.array_equal(h[0], x)


def sweep():
    n = np.arange(4096)
    for step, den, fs in [(2, 1, 48), (10001, 10000, 24), (9999, 10000, 24)]:
        def chirp(t):
            return np.cos(2*np.pi*(.1*t+4.9*t**2/(2*len(n)))/fs)
        out = convert(chirp(n), step, den, [0])[0, :, 0]
        t = np.arange(len(out))*step/den
        np.testing.assert_allclose(out[64:-64], chirp(t[64:-64]), atol=.00015)
        dc = convert(np.ones(len(n)), step, den, [0])[0, :, 0]
        np.testing.assert_allclose(dc[64:-64], 1, atol=2e-14, rtol=0)
    for mhz in (4.43361875, 5):
        phase = np.arange(64)
        angle = 2*np.pi*mhz*n[:512]/48
        out = (convert(np.cos(angle), 128, 64, phase)[:, :, 0] +
               1j*convert(np.sin(angle), 128, 64, phase)[:, :, 0])
        t = 2*np.arange(out.shape[1])+phase[:, None]/64
        gain = out[:, 32:-32]*np.exp(-2j*np.pi*mhz*t[:, 32:-32]/48)
        assert abs(20*np.log10(abs(gain))).max() < .05
        assert abs(np.angle(gain, deg=True)).max() < 1
    for mhz in (12.5, 15, 19):
        y = convert(np.cos(2*np.pi*mhz*n/48), 2, 1, [0])[0, 64:-64, 0]
        db = 10*np.log10(2*np.mean(y*y))
        print(f"48->24 MHz, {mhz} MHz alias: {db:.2f} dB")
        assert db < -65


def pal(root):
    def render(name, *flags):
        path = root/name
        check_call([exe, "--pal03", "black", "--out", path, "--pll", *flags])
        return (path/"lines.csv").read_bytes()
    assert render("base") == render("unity", "--resampler", "sinc")
    args = ["--resampler", "sinc", "--adc-ppm", "-50"]
    a = render("small", *args, "--block", "31")
    b = render("large", *args, "--block", "4096")
    assert a == b and a != render("cubic", "--adc-ppm", "-50")


if __name__ == "__main__":
    response()
    sweep()
    with TemporaryDirectory() as work:
        pal(Path(work))
