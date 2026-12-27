"""Render Shinjuku PAL presets as independent photos or one continuous PAL-03 take."""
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


def codec_options(result):
    return (["libx264rgb", "-qp", "0", "-pix_fmt", "rgb24"] if result.suffix == ".mkv"
             else ["libx264", "-crf", "15", "-pix_fmt", "yuv444p", "-movflags", "+faststart"])


def video(args, work, result):
    codec = codec_options(result)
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


def continuous(args, work, result):
    # Preserve the native raster through FFmpeg's rotation and timestamp
    # conversion. Send one complete take to the C encoder and receiver.
    raw = work / "source.rgb"
    count = 0
    size = None
    decode = [*FFMPEG, "-i", args.input, "-map", "0:v:0", "-an", "-vf",
              "fps=25:start_time=0", "-c:v", "ppm", "-pix_fmt", "rgb24", "-f", "image2pipe", "-"]
    with Popen(decode, stdout=PIPE) as reader, raw.open("wb") as f:
        for count, frame in enumerate(frames(reader.stdout), 1):
            _, dimensions, _, pixels = frame.split(b"\n", 3)
            if size is not None and size != dimensions:
                raise ValueError("Continuous PAL requires a fixed input size")
            size = dimensions
            f.write(pixels)
        if reader.wait():
            raise CalledProcessError(reader.returncode, reader.args)
    if not count:
        raise ValueError("No frames decoded")

    folder = args.keep or work / "pal03"
    folder.mkdir(parents=True)
    flags = PRESETS[args.mode].split()
    if args.seed is not None:
        flags[flags.index("--seed")+1] = str(args.seed)
    if args.block is not None:
        flags += ["--block", str(args.block)]
    crt = args.screen == "crt"
    if crt:
        flags.append("--crt-video")
    run([args.exe, "--pal03", "video", "--input", raw, "--input-size",
         *size.decode("ascii").split(), "--out", folder, "--pll", *flags], check=True)

    if crt:
        if (folder/"crt.rgb").stat().st_size != count*2*768*576*3:
            raise ValueError("CRT did not produce two fields per frame")
        source = ["-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "768x576",
                  "-framerate", "50", "-i", folder/"crt.rgb"]
        filters = []
    else:
        with (folder/"lines.csv").open() as f:
            if sum(1 for _ in f)-1 != count*576:
                raise ValueError("Incomplete PAL raster, use --screen crt")
        source = ["-framerate", f"25/{count}", "-i", folder/"fields.png"]
        filters = [f"untile=1x{2*count}", "weave=first_field=top"]
    filters += ["scale=1024:768:flags=area", "setsar=1"]
    audio = ["-an"]
    if args.sound == "source":
        source += ["-i", args.input]
        audio = ["-map", "1:a:0?", "-af", "aresample=async=1:first_pts=0,apad",
                 "-c:a", "flac" if result.suffix == ".mkv" else "aac"]
    run([*FFMPEG, *source, "-map", "0:v:0", *audio, "-vf", ",".join(filters),
         "-t", str(count/25), "-c:v", *codec_options(result), result], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path, help="photo.png, video.mp4 or lossless.mkv")
    parser.add_argument("--mode", choices=PRESETS, default="pal")
    parser.add_argument("--exe", type=Path, default=ROOT / "build" / ("degraded.exe" if os.name == "nt" else "degraded"))
    parser.add_argument("--video-mode", choices=("still-series", "continuous"), default="still-series")
    parser.add_argument("--sound", choices=("source", "mute"), default="mute")
    parser.add_argument("--screen", choices=("direct", "crt"), default="direct")
    parser.add_argument("--seed", type=int, help="override a continuous noise preset's seed")
    parser.add_argument("--keep", type=Path, help="new folder for PAL-03 diagnostics")
    parser.add_argument("--block", type=int, help="receiver block size in samples")
    args = parser.parse_args()
    if args.video_mode == "continuous":
        if args.output.suffix == ".png":
            parser.error("Continuous mode requires a video output")
        if args.seed is not None and ("--seed" not in PRESETS[args.mode] or not 0 <= args.seed < 2**32):
            parser.error("--seed requires a noisy preset and an unsigned 32-bit value")
        if args.block is not None and not 1 <= args.block <= 1048576:
            parser.error("--block must be between 1 and 1048576")
        if args.keep and (args.keep.exists() or args.keep.resolve() == args.output.resolve()):
            parser.error("--keep requires a new directory separate from the output")
    elif args.keep or args.block is not None or args.seed is not None or args.sound != "mute" or args.screen != "direct":
        parser.error("Receiver, diagnostics and audio options require --video-mode continuous")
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
        elif args.video_mode == "continuous":
            continuous(args, work, result)
        else:
            video(args, work, result)
        result.replace(args.output)


if __name__ == "__main__":
    try:
        main()
    except (CalledProcessError, OSError, ValueError) as error:
        raise SystemExit(str(error))
