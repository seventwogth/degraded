"""Decoded field parity, motion cadence, range and matrix on tagged media."""
import csv
import json
from pathlib import Path
from subprocess import run, PIPE
import sys
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image

script = Path(__file__).resolve().parents[1]/"app/render.py"


def render(path, name, *flags, camera="sensor", reject=False):
    out = path.parent/name
    result = run([sys.executable, script, path, out.with_suffix(".png"), "--exe", sys.argv[1],
                  "--keep", out, "--camera", camera, "--screen", "direct", "--vhs", "off", *flags],
                 stderr=PIPE, text=True)
    if reject:
        assert result.returncode and "interlaced input" in result.stderr
        return
    assert result.returncode == 0, result.stderr
    return out


def check(root):
    for order, levels in (("tff", "tv"), ("bff", "pc")):
        path = root/(order+".mkv")
        yuv = np.full((2, 3, 48, 64), 128, np.uint8)
        yuv[:, 0, ::2] = 60
        yuv[:, 0, 1::2] = 180
        yuv[:, 1], yuv[:, 2] = 104, 154
        run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-s", "64x48", "-pix_fmt", "yuv444p",
             "-r", "25", "-colorspace", "bt709", "-color_range", levels, "-i", "-", "-vf", "setfield="+order, "-colorspace", "bt709",
             "-color_range", levels, "-c:v", "ffv1", path], check=True, input=yuv.tobytes())
        folder = render(path, "auto-"+order, "--gain", "1", "--ccd-smear", "0")
        source = json.loads((folder/"take.json").read_text())["source"]
        assert source["display_order"] == order and source["input_fps"] == 50
        assert source["color_space"] == "bt709" and source["color_range"] == levels
        with (folder/"camera.csv").open() as f:
            rows = list(csv.DictReader(f))
        # BT.709 Y'CbCr -> RGB codes, then the camera input transfer.
        y = np.array([60, 180])
        cb, cr = np.array([-24, 26])/(224 if levels == "tv" else 255)
        y = (y-16)/219 if levels == "tv" else y/255
        rgb = np.stack([y+1.5748*cr, y-.187324*cb-.468124*cr, y+1.8556*cb], axis=-1)
        charge = rgb**2.2 @ [.299, .587, .114]
        expected = charge if order == "tff" else charge[::-1]
        np.testing.assert_allclose([float(r["charge"]) for r in rows], np.tile(expected, 2), atol=.006)
        assert [int(r["first_frame"]) for r in rows] == list(range(4))
        if order == "tff":
            render(path, "invalid", "--input-fps", "50", reject=True)
            flip = render(path, "flip", "--field-order", "bff", camera="off")
            with Image.open(flip/"fields.png") as im:
                x = np.array(im).reshape(4, 288, 1248, 3)
            assert (x[::2].mean(axis=(1,2,3))-x[1::2].mean(axis=(1,2,3)) > 80).all()


if __name__ == "__main__":
    with TemporaryDirectory() as work:
        check(Path(work))
