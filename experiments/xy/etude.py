"""An original continuous stereo score, observed on the same XY tube."""
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from scope import read_wav, render, screen, write_wav


# Each key is a sum of circular oscillators. Negative multipliers rotate clockwise.
KEYS = [
    {4: .73}, {4: .47, -5: .40}, {4: .36, -5: .51}, {4: .42, -11: .45},
    {7: .50, -11: .36}, {7: .55, -17: .33}, {7: .52, 17: .35},
    {5: .56, 17: .32}, {5: .55, -7: .33}, {5: .42, -7: .45}, {5: .73},
]


def score(rate):
    t = np.arange(12*rate)/rate
    span = 12/(len(KEYS)-1)
    signal = np.zeros(len(t), dtype=complex)
    for j, harmonics in enumerate(KEYS):
        u = np.clip((.9-np.abs(t/span-j))/.8, 0, 1)
        gain = u*u*(3-2*u)
        for k, amplitude in harmonics.items():
            signal += amplitude*gain*np.exp(2j*np.pi*(25*k*t+.09*t))
    return np.column_stack([-signal.imag, signal.real])


def movie(exe, out):
    wav = out/"etude.wav"
    write_wav(wav, score(48000), 48000)
    pairs, rate = read_wav(wav)
    with tempfile.TemporaryDirectory() as tmp:
        dose, light = render(exe, Path(tmp), "etude", pairs, rate, window=rate//50,
                             decay_ms=24, sigma_px=1.15)
        cmd = ["ffmpeg", "-v", "error", "-n", "-f", "rawvideo", "-pix_fmt", "rgb24",
               "-s", "512x512", "-framerate", "50", "-i", "-", "-i", wav,
               "-c:v", "libx264", "-crf", "15", "-preset", "fast", "-pix_fmt", "yuv420p",
               "-vf", "scale=1024:1024:flags=lanczos", "-c:a", "aac", "-b:a", "192k",
               "-af", "volume=-20dB,afade=t=in:d=0.1,afade=t=out:st=11.9:d=0.1",
               "-movflags", "+faststart", out/"etude.mp4"]
        with subprocess.Popen(cmd, stdin=subprocess.PIPE) as process:
            for frame in light:
                process.stdin.write(screen(frame).tobytes())
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, cmd)
        del dose, light, frame
