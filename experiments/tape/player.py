"""Build a standalone listening page with synchronised ten-second WAV loops."""
import base64
import json
from pathlib import Path
import wave

import numpy as np


def save_audio(out, name, samples):
    if samples.shape != (480000,) or not np.max(abs(samples)) < 1:
        raise ValueError(f"{name} clips or has the wrong duration")
    path = out / f"{name}.wav"
    with wave.open(str(path), "wb") as audio:
        audio.setparams((1, 2, 48000, samples.size, "NONE", "NONE"))
        audio.writeframes(np.rint(samples*32767).astype("<i2").tobytes())
    return base64.b64encode(path.read_bytes()).decode("ascii")


def save_page(out, template, tracks):
    root = Path(__file__).parent
    page = (root/template).read_text(encoding="utf-8")
    page = page.replace("/* STYLE */", (root/"player.css").read_text(encoding="utf-8"))
    page = page.replace("/* PLAYER */", (root/"player.js").read_text(encoding="utf-8"))
    (out/"index.html").write_text(page.replace("/* DATA */", json.dumps(tracks, allow_nan=False)),
                                  encoding="utf-8")
    print(out/"index.html")
