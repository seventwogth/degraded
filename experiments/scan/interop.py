"""Optional cross-check with pySSTV and colaclanth/sstv (see README)."""
import argparse
from pathlib import Path
import random

import numpy as np
from PIL import Image
from pysstv.color import MartinM1
import sstv.decode

from scan import receive, transmit


def chart():
    bars = np.array([[255, 255, 255], [255, 255, 0], [0, 255, 255], [0, 255, 0],
                     [255, 0, 255], [255, 0, 0], [0, 0, 255], [0, 0, 0]], np.uint8)
    frame = np.repeat(bars, 40, axis=0)[None].repeat(256, axis=0)
    frame[96:160] = np.arange(8).repeat(40)[None, :, None] * 36
    frame[160:] = frame[0, ::-1]
    return frame


def external(path):
    # Only suppress terminal output. The upstream progress bar requires a TTY.
    sstv.decode.progress_bar = lambda *a, **kw: None
    sstv.decode.log_message = lambda *a, **kw: None
    with path.open("rb") as file, sstv.decode.SSTVDecoder(file) as receiver:
        image = receiver.decode()
        if image is None or receiver.mode.NAME != "Martin 1":
            raise ValueError("External receiver did not recognize M1")
        image.save(path.with_suffix(".external.png"))
        return np.asarray(image)


def errors(a, b):
    diff = np.abs(a.astype(float) - b)
    return diff.mean(), diff[:, 20::40].mean()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    out = args.out
    out.mkdir(parents=True, exist_ok=False)
    source = chart()
    image = Image.fromarray(source)
    image.save(out / "chart.png")
    random.seed(42)
    MartinM1(image, 48000, 16).write_wav(str(out / "pysstv.wav"))
    transmit(args.binary.resolve(), "m1", image, out / "degraded.wav")
    results = {}
    for name in ("pysstv", "degraded"):
        path = out / (name + ".wav")
        own, lines = receive(args.binary.resolve(), "m1", path, path.with_suffix(".core.png"))
        assert lines["detected"].sum() == 256 and lines["missing"].sum() == 0
        other = external(path)
        for decoder, frame in (("core", own), ("external", other)):
            mae, centers = errors(source, frame)
            print(f"{name} -> {decoder}: MAE {mae:.3f}, centers {centers:.3f}")
            assert frame.shape == source.shape and mae < (3 if decoder == "core" else 45)
            assert np.array_equal(frame[[40, 220], 20::40] > 128, source[[40, 220], 20::40] > 128)
            results[name, decoder] = frame
    for decoder in ("core", "external"):
        mae, centers = errors(results["degraded", decoder], results["pysstv", decoder])
        print(f"{decoder}, change of encoder: MAE {mae:.3f}, centers {centers:.3f}")
        assert mae < 4


if __name__ == "__main__":
    main()
