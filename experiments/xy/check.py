"""Independent geometry, decay and stereo round-trip checks for XY-01."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

from scope import SIDE, read_wav, render, write_wav
from etude import score
from study import MODES, PERIOD, RATE, SETTINGS, drive, measure, path


def geometry(exe, folder):
    # A known period and a channel phase error, measured from the dose only.
    n, radius = 480, .6*SIDE/2
    angle = np.arange(2*n)*2*np.pi/n
    y, x = np.indices((SIDE, SIDE), dtype=float)
    x -= (SIDE-1)/2
    y = (SIDE-1)/2-y
    for offset in (0, 60, 120):
        phi = 2*np.pi*offset/n
        xy = .6*np.column_stack((np.cos(angle), np.sin(angle+phi)))
        dose, light = render(exe, folder, f"phase{offset}", xy, RATE, window=n, dark=2,
                             block=31, **SETTINGS)
        distribution = dose[1].astype(float)/(n/RATE)
        cross = np.sum(distribution*x*y)
        assert abs(2*cross/radius**2-np.sin(phi)) < .0001
        if offset == 0:
            r = np.hypot(x, y)
            assert abs(np.sum(distribution*r)-radius) < .01
            assert np.sqrt(np.sum(distribution*(r-radius)**2)) < 1.21
        if offset == 120:
            # Equal input voltages must leave a diagonal of the specified width.
            normal = np.sum(distribution*(x-y)**2)/2
            assert abs(normal-SETTINGS["sigma_px"]**2) < .001
        tau = SETTINGS["decay_ms"]/1000
        stored = tau*(1-np.exp(-2*n/RATE/tau))
        assert abs(light[2].sum(dtype=float)-stored*(1-np.exp(-n/RATE/tau))) < 1e-9
        assert not np.any(dose[2:])
        assert np.max(abs(light[3]-np.exp(-n/RATE/tau)*light[2])) < 1e-11

    # A blanked move must still advance the RC deflection channels.
    z = np.zeros(10)
    z[-1] = 1
    xy = np.zeros((10, 2))
    xy[1:, 0] = .8
    dose, _ = render(exe, folder, "step", xy, RATE, z, bandwidth_hz=1000)
    centre = np.sum(x*dose[0])*RATE
    predicted = .8*SIDE/2*(1-np.exp(-2*np.pi*1000*np.array([8, 9])/RATE).mean())
    assert abs(centre-predicted) < .001


def experiment(exe, folder):
    assert np.linalg.norm(score(8000), axis=1).max() < .9
    curve, distance = path()
    values = {}
    for mode in MODES:
        xy, current = drive(mode, curve, distance)
        wav = folder/(mode+".wav")
        write_wav(wav, np.tile(xy, (2, 1)), RATE)
        pairs, rate = read_wav(wav)
        assert rate == RATE and np.max(abs(pairs[:PERIOD]-xy)) <= 1/65536
        dose, _ = render(exe, folder, mode, pairs, rate, np.tile(current, 2),
                         window=PERIOD, **SETTINGS)
        if mode == "uniform":
            base = dose[1].copy()
        values[mode] = measure(dose[1], base)
        assert abs(values[mode]["total_ms"]-100) < 1e-5
    assert (folder/"brake.wav").read_bytes() == (folder/"level.wav").read_bytes()
    uniform = values["uniform"]["tip_us"]
    assert 4 < values["brake"]["tip_us"]/uniform < 6
    assert 6 < values["hold"]["tip_us"]/uniform < 8
    assert abs(values["level"]["tip_us"]/uniform-1) < .001
    assert values["level"]["moved_pct"] < .1
    for args in [("--window", "7"), ("--block", "0"), ("--sigma-px", "nan"),
                 ("--z", folder/"step-z.f32")]:
        result = subprocess.run([exe, folder/"uniform.f32", folder/"bad", folder/"bad2",
                                 *args], capture_output=True)
        assert result.returncode != 0 and not (folder/"bad").exists()
    existing = folder/"existing"
    existing.write_bytes(b"keep")
    result = subprocess.run([exe, folder/"uniform.f32", folder/"bad", existing], capture_output=True)
    assert result.returncode != 0 and not (folder/"bad").exists()
    assert existing.read_bytes() == b"keep"


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as root:
        geometry(Path(sys.argv[1]).resolve(), Path(root))
        experiment(Path(sys.argv[1]).resolve(), Path(root))
