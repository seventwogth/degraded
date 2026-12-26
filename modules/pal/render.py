"""Render the Shinjuku PAL presets with the project's still-image receiver."""
import argparse
import os
from pathlib import Path
from subprocess import DEVNULL, PIPE, CalledProcessError, Popen, run
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
PRESETS = {
    "pal": "",
    "filter": "--channel-c-pf 680",
    "echo": "--echo 0.32 --sync-c-pf 270",
    "noise": "--noise 0.070 --seed 28",
    "cutoff": "--channel-c-pf 2200",
    "drop": "--drop-burst 126 28",
    "warm": "--echo 0.20 --noise 0.021 --seed 5 --sync-c-pf 330 --loaded --channel-c-pf 150",
    "mixed": "--echo 0.11 --noise 0.055 --seed 28 --loaded --channel-c-pf 220",
}
FFMPEG = ["ffmpeg", "-nostdin", "-v", "error", "-xerror"]


def render(args, work, destination, frame=None, stdout=None):
    source = work / "input.png"
    run(["magick", args.input if frame is None else "ppm:-", "-strip", "-depth", "8",
         "PNG24:" + str(source)], input=frame, check=True)
    run([args.exe, "--image", source, "--out", work, *PRESETS[args.mode].split()],
        stdout=DEVNULL, check=True)
    raw = run(["magick", work / "decoded.png", "-filter", "Triangle", "-resize", "1024x768!",
         "-strip", "-depth", "8", destination], stdout=PIPE if stdout else None, check=True)
    if stdout is not None:
        if len(raw.stdout) != 1024 * 768 * 3:
            raise ValueError("Invalid RGB24 frame size after resize")
        stdout.write(raw.stdout)


def frames(stream):
    # FFmpeg emits a three-line P6 header per frame, including after autorotation.
    while magic := stream.readline():
        size = stream.readline()
        depth = stream.readline()
        if magic != b"P6\n" or depth != b"255\n":
            raise ValueError("Expected RGB24 PPM frames from FFmpeg")
        width, height = map(int, size.split())
        if width <= 0 or height <= 0:
            raise ValueError("Invalid PPM dimensions")
        count = width * height * 3
        data = stream.read(count)
        if len(data) != count:
            raise ValueError("Truncated video frame")
        yield magic + size + depth + data


def video(args, work, result):
    codec = (["libx264rgb", "-qp", "0", "-pix_fmt", "rgb24"] if result.suffix == ".mkv"
             else ["libx264", "-crf", "15", "-pix_fmt", "yuv444p", "-movflags", "+faststart"])
    decode = [*FFMPEG, "-i", args.input, "-an", "-vf", "fps=25", "-c:v", "ppm",
              "-pix_fmt", "rgb24", "-f", "image2pipe", "-"]
    encode = [*FFMPEG, "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1024x768",
              "-framerate", "25", "-i", "-", "-c:v", *codec, result]
    with Popen(decode, stdout=PIPE) as reader, Popen(encode, stdin=PIPE) as writer:
        count = 0
        for count, frame in enumerate(frames(reader.stdout), 1):
            render(args, work, "rgb:-", frame, writer.stdin)
        writer.stdin.close()
        for process in (reader, writer):
            if process.wait():
                raise CalledProcessError(process.returncode, process.args)
        if not count:
            raise ValueError("No frames decoded")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path, help="photo.png, video.mp4 or lossless.mkv")
    parser.add_argument("--mode", choices=PRESETS, default="pal")
    parser.add_argument("--exe", type=Path, default=ROOT / "build" / "degraded")
    args = parser.parse_args()
    args.input = args.input.resolve()
    args.exe = args.exe.resolve()
    if args.output.suffix not in (".png", ".mp4", ".mkv"):
        parser.error("Expected .png, .mp4 or .mkv output")
    if args.input == args.output.resolve():
        parser.error("Choose a separate output file")
    if not args.exe.is_file():
        parser.error(f"Build degraded first or set --exe (missing {args.exe})")
    os.environ.setdefault("MAGICK_THREAD_LIMIT", "1")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.output.parent) as directory:
        work = Path(directory).resolve()
        result = work / ("result" + args.output.suffix)
        if result.suffix == ".png":
            render(args, work, result)
        else:
            video(args, work, result)
        result.replace(args.output)


if __name__ == "__main__":
    try:
        main()
    except (CalledProcessError, OSError, ValueError) as error:
        raise SystemExit(str(error))
