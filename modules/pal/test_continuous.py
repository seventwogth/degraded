"""Check PAL-03 history before resizing, then verify the exported media clock."""
import csv
import json
from pathlib import Path
import random
from subprocess import check_call, check_output, run, PIPE
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image


FF = ["ffmpeg", "-v", "error", "-nostdin"]
RENDER = [sys.executable, Path(__file__).with_name("render.py"), "--exe", sys.argv[1]]


def make_clip(path, first=None):
    frames = np.full((4, 120, 160, 3), 128, np.uint8)
    frames[:, :15, :80] = [220, 10, 30]
    frames[:, :15, 80:] = [50, 200, 0]
    if first is not None:
        frames[0] = first
    check_output([*FF, "-f", "rawvideo", "-s", "160x120", "-pix_fmt", "rgb24",
                  "-framerate", "25", "-i", "-", "-f", "lavfi", "-i",
                  "sine=frequency=750:sample_rate=48000:duration=0.16",
                  "-c:v", "ffv1", "-pix_fmt", "bgr0", "-c:a", "pcm_s16le", path],
                 input=frames.tobytes())


def render(source, name, mode="pal", *flags):
    folder = source.parent/name
    check_call([*RENDER, source, folder.with_suffix(".mkv"), "--video-mode", "continuous",
                "--keep", folder, "--mode", mode, *flags])
    return folder


def fields(folder):
    with Image.open(folder/"fields.png") as image:
        return np.array(image).reshape(8, 288, 1248, 3)


def check_pts(folder, rate, audio=False):
    path = folder.with_suffix(".mkv")
    data = json.loads(check_output(["ffprobe", "-v", "error", "-show_frames", "-of", "json", path]))
    video = [f for f in data["frames"] if f["media_type"] == "video"]
    sound = [f for f in data["frames"] if f["media_type"] == "audio"]
    assert [float(f["pts_time"]) for f in video] == [i/rate for i in range(rate*4//25)]
    assert all((f["width"], f["height"]) == (1024, 768) for f in video)
    if audio:
        assert float(sound[0]["pts_time"]) == 0
        assert sum(f["nb_samples"] for f in sound) == 7680
        def pcm(clip):
            return check_output([*FF, "-i", clip, "-map", "0:a", "-f", "s16le", "-"])
        assert pcm(path) == pcm(folder.parent/"chart.mkv")
    else:
        assert not sound


def check(root):
    source = root/"chart.mkv"
    make_clip(source)
    clean = render(source, "clean", "pal", "--sound", "source")
    check_pts(clean, 25, True)
    centre = np.s_[:, 64:-32, 80:-80]
    assert fields(clean)[centre].std() < .01
    rng = random.Random(709379)
    noisy = []
    for i, seed in enumerate((17, 17, 18)):
        take = render(source, f"noise{i}", "noise", "--seed", str(seed),
                      "--block", str(rng.randrange(37, 4096)))
        noisy.append(fields(take))
    assert np.array_equal(noisy[0], noisy[1])
    assert not np.array_equal(noisy[0], noisy[2])
    x = noisy[0][centre].astype(float)
    assert np.all(abs(x[2:]-x[:-2]).mean(axis=(1, 2, 3)) > 5)
    drop = render(source, "drop", "drop")
    with (drop/"lines.csv").open() as f:
        burst = np.array([float(r["burst_V"]) for r in csv.DictReader(f)]).reshape(8, 288)
    assert np.all(burst[:, 126:154] < .001)
    assert np.all(burst[:, [125, 154]] > .12)

    takes = []
    for first in (0, 255):
        clip = root/f"in{first}.mkv"
        make_clip(clip, first)
        take = render(clip, f"crt{first}", "pal", "--screen", "crt")
        check_pts(take, 50)
        takes.append(take)
    a, b = takes
    # The receiver converges before the display. Check the load on the
    # first common field separately from the final decoded RGB.
    def expansion(take):
        with (take/"lines.csv").open() as f:
            return np.array([float(r["expansion"]) for r in csv.DictReader(f)])
    assert expansion(b)[576] - expansion(a)[576] > .03
    assert np.array_equal(fields(a)[4:], fields(b)[4:])
    def crt(take):
        return np.fromfile(take/"crt.rgb", np.uint8).reshape(8, 576, 768, 3)
    assert not np.array_equal(crt(a)[4], crt(b)[4])
    for flags in (["--seed", "7"], ["--video-mode", "continuous", "--seed", "7"],
                  ["--screen", "crt"], ["--sound", "source"]):
        result = run([*RENDER, source, root/"bad.mkv", *flags], stderr=PIPE)
        assert result.returncode == 2 and not (root/"bad.mkv").exists()


if __name__ == "__main__":
    with TemporaryDirectory() as work:
        check(Path(work))
