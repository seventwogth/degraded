"""Run from the project root after building degraded."""
import sys
from io import BytesIO
from pathlib import Path
from subprocess import PIPE, run
from tempfile import TemporaryDirectory

from render import PRESETS, ROOT, frames

exe = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "build/degraded"
cli = [sys.executable, Path(__file__).with_name("render.py"), "--exe", exe]
ffmpeg = ["ffmpeg", "-v", "error"]


def rgb(path):
    return run([*ffmpeg, "-i", path, "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
               stdout=PIPE, check=True).stdout


try:
    list(frames(BytesIO(b"P6\n2 1\n255\nshort")))
except ValueError as error:
    assert "Truncated" in str(error)
else:
    raise AssertionError("Accepted truncated PPM")


with TemporaryDirectory() as directory:
    work = Path(directory)
    clip = work / "clip.mkv"
    run([*ffmpeg, "-f", "lavfi", "-i", "testsrc=size=640x360:rate=25",
         "-frames:v", "2", "-c:v", "ffv1", "-pix_fmt", "bgr0", clip], check=True)
    run([*ffmpeg, "-i", clip, "-pix_fmt", "rgb24", work / "%d.png"], check=True)
    outputs = set()
    for mode in PRESETS:
        photo = work / (mode + ".png")
        run([*cli, work / "1.png", photo, "--mode", mode], check=True)
        first = rgb(photo)
        assert len(first) == 1024 * 768 * 3
        assert first not in outputs, mode
        outputs.add(first)
        movie = work / (mode + ".mkv")
        run([*cli, clip, movie, "--mode", mode], check=True)
        run([*cli, work / "2.png", photo, "--mode", mode], check=True)
        decoded = rgb(movie)
        assert len(decoded) == 2 * len(first) and decoded == first + rgb(photo), mode
