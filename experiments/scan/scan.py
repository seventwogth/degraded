"""PNG / mono PCM16 WAV bridge for degraded_scan. No timing side channel."""
import argparse
import io
from pathlib import Path
import subprocess
import tempfile
import wave

import numpy as np
from PIL import Image, ImageOps

RATE = 48000
SIZE = {"gray": (160, 120), "m1": (320, 256)}
CORRECTION = ("none", "tone", "time", "both")


def fit(image, mode):
    return ImageOps.fit(ImageOps.exif_transpose(image).convert("RGB"), SIZE[mode],
                        method=Image.Resampling.LANCZOS)


def write_wav(path, signal):
    if not np.isfinite(signal).all() or np.max(np.abs(signal)) > 1:
        raise ValueError("Audio must be finite and within ±1")
    pcm = np.clip(np.rint(signal * 32768), -32768, 32767).astype("<i2")
    with path.open("xb") as file, wave.open(file, "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", "NONE"))
        wav.writeframes(pcm.tobytes())


def read_wav(path):
    with wave.open(str(path), "rb") as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, RATE):
            raise ValueError("Expected 48000 Hz, mono, PCM16")
        raw = wav.readframes(wav.getnframes())
        if len(raw) != wav.getnframes() * 2:
            raise ValueError("Truncated WAV")
    return np.frombuffer(raw, "<i2").astype("<f4") / 32768


def transmit(binary, mode, image, path):
    if image.size != SIZE[mode] or image.mode != "RGB":
        raise ValueError("Expected RGB image at scan resolution")
    with tempfile.TemporaryDirectory() as folder:
        rgb, audio = Path(folder) / "in.rgb", Path(folder) / "out.f32"
        rgb.write_bytes(image.tobytes())
        subprocess.run([binary, mode, "encode", rgb, audio], check=True)
        write_wav(path, np.fromfile(audio, "<f4"))


def receive(binary, mode, path, output, correction="both", window=81, *, allow_unlock=False):
    trace = output.with_suffix(".csv")
    if output.exists() or trace.exists():
        raise FileExistsError(f"Choose new output paths for {output} and {trace}")
    with tempfile.TemporaryDirectory() as folder:
        audio, rgb = Path(folder) / "in.f32", Path(folder) / "out.rgb"
        read_wav(path).tofile(audio)
        result = subprocess.run([binary, mode, "decode", audio, rgb, correction, str(window)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE if allow_unlock else None,
                                text=True)
        if allow_unlock and result.returncode == 1 and result.stderr.strip() == (
                f"Cannot lock to header and lines in {audio}"):
            return None, None
        result.check_returncode()
        image = Image.frombytes("RGB", SIZE[mode], rgb.read_bytes())
    with output.open("xb") as file:
        image.save(file, format="PNG")
    trace.write_text(result.stdout)
    return np.asarray(image), np.genfromtxt(io.StringIO(result.stdout), names=True, delimiter=",")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("mode", choices=SIZE)
    commands = parser.add_subparsers(dest="operation", required=True)
    encode = commands.add_parser("encode")
    encode.add_argument("image", type=Path)
    encode.add_argument("wav", type=Path)
    decode = commands.add_parser("decode")
    decode.add_argument("wav", type=Path)
    decode.add_argument("png", type=Path)
    decode.add_argument("--correction", choices=CORRECTION, default="both")
    decode.add_argument("--window", type=int, default=81)
    args = parser.parse_args()
    if args.operation == "encode":
        with Image.open(args.image) as source:
            transmit(args.binary.resolve(), args.mode, fit(source, args.mode), args.wav)
    else:
        receive(args.binary.resolve(), args.mode, args.wav, args.png, args.correction, args.window)


if __name__ == "__main__":
    main()
