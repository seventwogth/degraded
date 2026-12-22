"""Stereo PCM interchange and visualisation of the linear XY planes."""
import argparse
from pathlib import Path
import subprocess
import wave

import numpy as np
from PIL import Image, ImageFilter

SIDE = 512


def write_wav(path, xy, rate):
    if not np.isfinite(xy).all() or np.max(np.abs(xy)) > 1:
        raise ValueError("XY voltage exceeds PCM full scale")
    pcm = np.rint(np.clip(xy*32768, -32768, 32767)).astype("<i2")
    with wave.open(str(path), "wb") as stream:
        stream.setparams((2, 2, rate, 0, "NONE", "not compressed"))
        stream.writeframes(pcm.tobytes())


def read_wav(path):
    with wave.open(str(path), "rb") as stream:
        rate, frames = stream.getframerate(), stream.getnframes()
        if (stream.getnchannels(), stream.getsampwidth()) != (2, 2) or not 8000 <= rate <= 192000:
            raise ValueError("Expected stereo PCM16, 8000..192000 Hz")
        samples = np.frombuffer(stream.readframes(frames), "<i2")
    if not frames or len(samples) != 2*frames:
        raise ValueError("Empty or truncated WAV")
    return samples.reshape(-1, 2).astype("<f4")/32768, rate


def render(exe, folder, stem, xy, rate, z=None, **options):
    src = folder/(stem+".f32")
    dose = folder/(stem+"-dose.f32")
    light = folder/(stem+"-light.f32")
    xy.astype("<f4").tofile(src)
    cmd = [exe, src, dose, light, "--rate", rate]
    if z is not None:
        current = folder/(stem+"-z.f32")
        z.astype("<f4").tofile(current)
        cmd.extend(["--z", current])
    for key, value in options.items():
        cmd.extend(["--"+key.replace("_", "-"), value])
    with (folder/(stem+".csv")).open("wb") as log:
        subprocess.run(list(map(str, cmd)), stdout=log, check=True)
    return tuple(np.memmap(p, dtype="<f4", mode="r").reshape(-1, SIDE, SIDE)
                 for p in (dose, light))


def screen(plane):
    # A single tone curve across all views. Scatter is for the viewer only.
    value = np.maximum(plane*1e6, 0)
    core = Image.fromarray(np.rint(255*(1-np.exp(-value/6))).astype("uint8"))
    near = np.asarray(core.filter(ImageFilter.GaussianBlur(3)), dtype=float)/255
    far = np.asarray(core.filter(ImageFilter.GaussianBlur(13)), dtype=float)/255
    v = value + 3*near + 2*far
    rgb = np.stack((6+249*(1-np.exp(-v/8)), 15+240*(1-np.exp(-v/1.45)),
                    16+238*(1-np.exp(-v/3.5))), axis=2)
    return Image.fromarray(np.rint(rgb).astype("uint8"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Expose a virtual XY scope from a PCM16 stereo WAV.")
    parser.add_argument("exe", type=Path)
    parser.add_argument("wav", type=Path)
    parser.add_argument("out", type=Path, help="new output directory")
    parser.add_argument("--window", type=int, help="pairs per exposure, must divide the file length")
    parser.add_argument("--z", type=Path, help="one float32 LE current in [0,1] per pair")
    parser.add_argument("--decay-ms", type=float, default=8)
    parser.add_argument("--sigma-px", type=float, default=1.2)
    parser.add_argument("--bandwidth-hz", type=float, default=0)
    parser.add_argument("--dark", type=int, default=0, help="extra exposures after blanking")
    args = parser.parse_args()
    try:
        xy, rate = read_wav(args.wav)
        window = len(xy) if args.window is None else args.window
        if window <= 0 or len(xy) % window:
            parser.error("Need whole exposure windows")
        z = None
        if args.z:
            if args.z.stat().st_size != len(xy)*4:
                parser.error("Z must have one float32 value per pair")
            z = np.fromfile(args.z, "<f4")
        args.out.mkdir(parents=True, exist_ok=False)
        dose, light = render(args.exe.resolve(), args.out, "scope", xy, rate, z,
                             window=window, dark=args.dark, decay_ms=args.decay_ms,
                             sigma_px=args.sigma_px, bandwidth_hz=args.bandwidth_hz)
        for n, (energy, emitted) in enumerate(zip(dose, light, strict=True)):
            screen(energy).save(args.out/f"dose-{n:04d}.png")
            screen(emitted).save(args.out/f"light-{n:04d}.png")
    except (ValueError, OSError, wave.Error, EOFError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
