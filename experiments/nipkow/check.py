"""Independent aperture integral and optical measurement of the sweep boundary."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

from study import H, W, MODES, TX, WINDOW, profile, run, statistics


def reference(image, samples):
    # Dense Cartesian quadrature, independent of the core's polar rings.
    t = (np.arange(160)+.5)/80-1
    u, v = np.meshgrid(t, t)
    disk = u*u+v*v < 1
    dx, dy = 3.1*u[disk], 3.1*v[disk]
    padded = np.pad(image, 50)
    values = []
    for sample in samples:
        hole, within = divmod(sample, 256)
        angle = np.deg2rad((within+.5)*12/256-6)
        radius = 245.15-.7*hole
        x = (radius*np.cos(angle)-223.3)*10+49.5+dx
        y = (22.4-radius*np.sin(angle))*10+49.5+dy
        ix, iy = x.astype(int), y.astype(int)
        a, b = x-ix, y-iy
        top = padded[iy, ix]*(1-a) + padded[iy, ix+1]*a
        bottom = padded[iy+1, ix]*(1-a) + padded[iy+1, ix+1]*a
        values.append(((1-b)*top+b*bottom).mean())
    return np.array(values)*3.3*np.pi*.31**2


def check(exe, folder):
    image = np.random.default_rng(72).random((H, W)).astype("<f4")
    src = folder / "input.f32"
    signal = folder / "volts.f32"
    image.tofile(src)
    run(exe, "transmit", src, signal, dict(TX, cutoff_hz=0), block=31)
    volts = np.fromfile(signal, "<f4")
    samples = np.arange(0, WINDOW, 13)
    diff = volts[samples]-reference(image, samples)
    print(f"Aperture: peak {abs(diff).max():.6g} V, RMS {np.sqrt((diff**2).mean()):.6g} V")
    assert abs(diff).max() < .0015 and np.sqrt((diff**2).mean()) < .0004
    # One-pole response from the unfiltered measurement.
    filtered = folder / "filtered.f32"
    run(exe, "transmit", src, filtered, TX)
    impulse = np.exp(-np.pi/4*np.arange(64))*(1-np.exp(-np.pi/4))
    expected = np.convolve(volts, impulse)[:WINDOW]
    assert np.max(np.abs(expected-np.fromfile(filtered, "<f4"))) < 1e-7

    white = folder / "white.f32"
    np.ones((H, W), "<f4").tofile(src)
    tx = run(exe, "transmit", src, white, TX, frames=26)
    assert tx[-1]["phase_start_steps"] == 750
    for name, count in (("sync", 2), ("offset", 3), ("fast", 26), ("slow", 8)):
        config = MODES[name]
        part = folder / "part.f32"
        part.write_bytes(white.read_bytes()[:count*WINDOW*4])
        path = folder / f"{name}.f32"
        rx = run(exe, "receive", part, path, config, block=113)
        fields = np.fromfile(path, "<f4").reshape(count, H, W)
        if name == "sync":
            ref = profile(fields[1])
            assert ref.min() > 0
        rows = list(statistics(name, config, tx[:count], rx, fields, ref))
        positions = [r["observed_y_mm"] for r in rows]
        for r in rows:
            if r["error_mm"] is not None:
                assert abs(r["error_mm"]) < .02
                assert abs(r["error_mm"]) < abs(r["observed_y_mm"]-r["pitch_y_mm"])
        if name == "sync":
            assert positions == [None, None]
        elif name == "offset":
            assert 34 < positions[0] < 35 and np.ptp(positions) < .001
        elif name == "fast":
            assert 33 < positions[6] < 35 and 9 < positions[18] < 11
            assert rows[25]["delta_steps"] == 1 and positions[25] is None
        else:
            assert 9 < positions[6] < 11 and positions[5] < positions[6]
    for args in [("receive", src, folder/"bad"), ("transmit", src, folder/"bad", "--frames", 0),
                 ("receive", white, folder/"bad", "--rpm", "nan"), ("transmit", src, signal)]:
        assert subprocess.run([exe, *map(str, args)], capture_output=True).returncode != 0
    assert np.array_equal(volts, np.fromfile(signal, "<f4"))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        check(Path(sys.argv[1]).resolve(), Path(folder))
