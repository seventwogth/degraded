"""Independent reference for the copier CLI and PRINT-01 measurements."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

from study import MACHINE, plan, run
from target import metrics, register, target


def gaussian(a, sigma):
    k = int(np.ceil(3*sigma))
    x = np.arange(-k, k+1)
    mask = np.exp(-(x*x + x[:, None]**2)/(2*sigma*sigma))
    windows = np.lib.stride_tricks.sliding_window_view(np.pad(a, k, mode="edge"), mask.shape)
    return np.einsum("ijkl,kl->ij", windows, mask/mask.sum())


def check(exe, folder):
    # A non-square test sheet under a known change of scale and translation.
    w, h = 117, 75
    a = np.random.default_rng(71).random((h, w), dtype=np.float32)
    src = folder / "page.f32"
    a.astype("<f4").tofile(src)
    pose = [.123, -.078, 1.02]
    silent = dict(grid=[10], optics=[.075, 0], develop=[.49, .93],
                  transfer=[.98, 0, .05], paper=[.94, .04, 0], pose=pose)
    result = folder / "result.f32"
    run(exe, "copy", src, result, (w, h), silent)
    x, y = np.arange(w), np.arange(h)
    sx = (x-x.mean()-1.23)/1.02+x.mean()
    sy = (y-y.mean()+.78)/1.02+y.mean()
    rows = np.stack([np.interp(sx, np.arange(-1, w+1), np.r_[.94, row, .94]) for row in a])
    image = np.stack([np.interp(sy, np.arange(-1, h+1), np.r_[.94, col, .94]) for col in rows.T]).T
    t = np.clip(.5 + (.51-gaussian(image, .75))/.93, 0, 1)
    expected = .94 - .9*.98*gaussian(3*t*t-2*t**3, .5)
    observed = np.fromfile(result, "<f4").reshape(h, w)
    error = np.max(np.abs(observed-expected))
    print(f"Two-dimensional reference, peak reflectance error {error:.3g}")
    assert error < 4e-8
    # The intermediate file rounds the readout once to binary32.
    combined = folder / "combined.f32"
    exposure = folder / "exposure.f32"
    split = folder / "split.f32"
    opts = dict(MACHINE, **plan(72)[0])
    run(exe, "copy", src, combined, (w, h), opts)
    run(exe, "read", src, exposure, (w, h), opts)
    run(exe, "print", exposure, split, (w, h), opts)
    assert np.max(np.abs(np.fromfile(combined, "<f4") - np.fromfile(split, "<f4"))) < 1.3e-7
    for args in [("read", w, h, src, result), ("copy", w+1, h, src, folder/"bad"),
                 ("copy", w, h, src, folder/"bad", "--pose", "nan", 1, 1),
                 ("read", w, h, src, folder/"bad", "--seeds", -1, 3)]:
        assert subprocess.run([exe, *map(str, args)], capture_output=True).returncode != 0
    assert np.array_equal(observed.ravel(), np.fromfile(result, "<f4"))

    # Check the two branches with a reduced sheet and the full 50-step schedule.
    np.full((h, w), .5, dtype="<f4").tofile(src)
    prev = src
    for i, step in enumerate(plan(72)):
        output = folder / f"copy-{i}"
        run(exe, "copy", prev, output, (w, h), dict(MACHINE, **step))
        if i in (0, 49):
            direct = folder / f"direct-{i}"
            run(exe, "copy", src, direct, (w, h), dict(MACHINE, **step))
            assert (direct.read_bytes() == output.read_bytes()) == (i == 0)
        prev = output
    assert np.fromfile(prev, "<f4").reshape(h, w)[20:-20, 20:-20].mean() < .2
    assert .47 < np.fromfile(direct, "<f4").mean() < .52


def check_target():
    a = target()
    aligned, pose = register(np.roll(a, (3, -4), (0, 1)))
    assert abs(pose["dx_px"]+4) < .001 and abs(pose["dy_px"]-3) < .001
    m = metrics(aligned, a, a)
    assert m["mae_original"] == 0 and abs(m["amplitude_4"]-.3) < 1e-6
    assert m["light_width_6_px"] == 6 and m["dark_min_px"] == 1
    aligned[338, 600:620] = 1
    aligned[353:355, 550:730] = 1
    m = metrics(aligned, a, a)
    assert m["dark_gaps"] == 1 and m["dark_lost"] == 1 and m["dark_min_px"] == 3


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        check(Path(sys.argv[1]).resolve(), Path(folder))
    check_target()
