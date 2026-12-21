"""Compare the same PAL recording on different decks. FFmpeg handles video I/O."""
from argparse import ArgumentParser
from base64 import b64encode
import csv
import json
from fractions import Fraction
from math import ceil
from pathlib import Path
import shutil
from subprocess import PIPE, run
from tempfile import TemporaryDirectory


def arguments():
    parser = ArgumentParser()
    parser.add_argument("exe", type=Path)
    sources = parser.add_mutually_exclusive_group()
    sources.add_argument("--shinjuku", type=Path, help="Basile Morin's Shinjuku photograph as PNG")
    sources.add_argument("--video", type=Path, help="progressive video, central 4:3 crop")
    sources.add_argument("--tokyo", type=Path, help="First nights in Tokyo by Guillaume J. Lauzier")
    parser.add_argument("--start", type=float, help="video offset in seconds (default 32 for --tokyo, 0 otherwise)")
    parser.add_argument("--frames", type=int, help="video frames at 25 fps (default 150)")
    parser.add_argument("--previous", type=Path, help="optional previous executable with PAL-03 replay and VHS worn")
    test = parser.add_mutually_exclusive_group()
    test.add_argument("--lens-test", action="store_true", help="compare focus and shutter timing without VHS (NumPy)")
    test.add_argument("--camera-test", action="store_true", help="compare three camera inputs without VHS (NumPy)")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if not shutil.which("ffmpeg"):
        parser.error("FFmpeg with libvpx-vp9 is required for the video gallery")
    if (args.camera_test or args.lens_test) and (not (args.video or args.tokyo) or args.previous):
        parser.error("camera and lens tests need --video or --tokyo and cannot use --previous")
    if args.out is None:
        args.out = Path("degraded-out")/("scene" if args.lens_test else "camera-input" if args.camera_test else "vhs")
    if (args.video or args.tokyo) and not shutil.which("ffprobe"):
        parser.error("ffprobe is required to read native video dimensions")
    if args.start is not None and not 0 <= args.start < float("inf"):
        parser.error("--start must be a finite, non-negative time")
    if args.frames is not None and args.frames < 1:
        parser.error("--frames must be positive")
    if args.video or args.tokyo:
        args.frames = args.frames or 150
        if args.start is None:
            args.start = 32 if args.tokyo else 0
    elif args.start is not None or args.frames is not None:
        parser.error("--start and --frames need --video or --tokyo")
    else:
        args.frames = 20
    return args


def modes(args):
    if args.lens_test:
        return ["sensor", "lens", "focus", "native"]
    if args.camera_test:
        return ["late", "control", "camera", "difference"]
    keys = ["pal", "sp", "worn", "repair", "tracking"]
    if args.previous:
        keys.append("original")
    if args.video or args.tokyo:
        keys.append("camera")
    if args.video or args.tokyo or args.shinjuku:
        keys.append("ccd")
    return keys


def prepare_video(args, path, mode="late"):
    video = args.video or args.tokyo
    width, height = 768, 576
    filters = ["fps=25"]
    count = args.frames
    options = []
    if mode in ("camera", "native"):
        probe = run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                     "stream=width,height,avg_frame_rate:stream_side_data=rotation", "-of", "json", video],
                    check=True, stdout=PIPE)
        stream = json.loads(probe.stdout)["streams"][0]
        width, height = stream["width"], stream["height"]
        # FFmpeg autorotates before filtering.
        if any(item.get("rotation", 0) % 180 == 90 for item in stream.get("side_data_list", [])):
            width, height = height, width
        options = ["--input-size", str(width), str(height)]
        if mode == "native":
            rate = Fraction(stream["avg_frame_rate"])
            if not 1 <= rate <= 1000:
                raise ValueError("expected a constant source rate from 1 to 1000 fps")
            count = ceil(args.frames*rate/25)
            filters.clear()
            options.extend(["--input-fps", str(float(rate))])
    else:
        if mode == "control":
            filters.append("format=rgb24")
        filters.extend(["scale=768:576:force_original_aspect_ratio=increase:flags=area", "crop=768:576"])
    filters.append("format=rgb24")
    timing = ["-fps_mode", "passthrough"] if mode == "native" else []
    run(["ffmpeg", "-y", "-nostdin", "-v", "error", "-ss", str(args.start), "-i", video,
         "-map", "0:v:0", "-frames:v", str(count), *timing, "-an", "-vf", ",".join(filters),
         "-f", "rawvideo", path], check=True)
    if path.stat().st_size != width*height*3*count:
        raise ValueError("incomplete clip, select an earlier --start or fewer --frames")
    return options


def check_lines(root, key, frames):
    with (root/"lines.csv").open() as stream:
        if sum(1 for _ in csv.DictReader(stream)) != frames*576:
            raise ValueError(f"missing lines for {key}")


def preview(inputs, filters, path, quality):
    run(["ffmpeg", "-nostdin", "-v", "error", "-y", *inputs, "-vf",
         filters+"scale=768:576:flags=area,setsar=1,format=yuv420p",
         "-c:v", "libvpx-vp9", "-threads", "4", "-row-mt", "1", "-cpu-used", "4",
         "-crf", str(quality), "-b:v", "0", "-an", path], check=True)


def encode(root, out, key, frames):
    check_lines(root, key, frames)
    if key not in ("pal", "camera"):
        shutil.copyfile(root/"vhs.csv", out/(key+".csv"))
    preview(["-framerate", f"25/{frames}", "-i", root/"fields.png"],
            f"untile=1x{2*frames},weave=first_field=top,", out/(key+".webm"), 22)


def compare_camera(root, out, frames, optics=False):
    # Measure the decoder's RGB8 samples before resizing or VP9 compression.
    import numpy as np
    pairs = [("late", "camera"), ("late", "control"), ("control", "camera")]
    if optics:
        pairs = [("sensor", "lens"), ("sensor", "focus"), ("sensor", "native"),
                 ("lens", "focus"), ("lens", "native")]
    shape = (frames, 576, 1248, 3)
    clips = {key: np.memmap(root/(key+".rgb"), mode="r", dtype=np.uint8, shape=shape)
             for key in {item for pair in pairs for item in pair}}
    with (out/"metrics.csv").open("w", newline="") as table, (root/"difference.rgb").open("wb") as diff:
        writer = csv.writer(table)
        writer.writerow(["frame", "left", "right", "mae", "p99", "max"])
        for left, right in pairs:
            total = np.zeros(256, dtype=np.int64)
            for i, (a, b) in enumerate(zip(clips[left], clips[right])):
                delta = np.abs(a.astype(np.int16)-b)
                hist = np.bincount(delta.ravel(), minlength=256)
                total += hist
                writer.writerow([i, left, right, delta.mean(),
                                 np.searchsorted(hist.cumsum(), .99*delta.size), delta.max()])
                if not optics and (left, right) == pairs[0]:
                    np.minimum(delta*16, 255).astype(np.uint8).tofile(diff)
            writer.writerow(["all", left, right, total@np.arange(256)/total.sum(),
                             np.searchsorted(total.cumsum(), .99*total.sum()), np.flatnonzero(total)[-1]])


def camera_test(args):
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        for key in modes(args):
            if key == "difference":
                continue
            # Reuse exactly the same native-size 25p samples for all optical
            # comparisons except the independent shutter timing experiment.
            if key not in ("lens", "focus"):
                size = prepare_video(args, root/"frames.rgb", "camera" if key == "sensor" else key)
            camera = ["--lens"] if key in ("lens", "focus", "native") else ["--camcorder"]
            if key == "focus":
                camera.extend(["--focus-m", ".16"])
            run([args.exe.resolve(), "--out", root, "--pal03", "video", "--input", root/"frames.rgb",
                 *camera, "--ccd-smear", ".09", *size], check=True)
            # A whole final source frame can span more than one PAL frame.
            frames = (root/"cvbs.f32").stat().st_size//(960000*4)
            if frames < args.frames:
                raise ValueError("not enough complete PAL frames")
            check_lines(root, key, frames)
            run(["ffmpeg", "-nostdin", "-v", "error", "-framerate", f"25/{frames}",
                 "-i", root/"fields.png", "-vf", f"untile=1x{2*frames},weave=first_field=top,format=rgb24",
                 "-frames:v", str(args.frames), "-f", "rawvideo", root/(key+".rgb")], check=True)
        compare_camera(root, args.out, args.frames, args.lens_test)
        for key in modes(args):
            preview(["-f", "rawvideo", "-video_size", "1248x576", "-pixel_format", "rgb24",
                     "-framerate", "25", "-i", root/(key+".rgb")], "", args.out/(key+".webm"), 12)


def render(args):
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        exe = args.exe.resolve()
        video = args.video or args.tokyo
        if video:
            prepare_video(args, root/"frames.rgb")
            scene = ["video", "--input", root/"frames.rgb"]
        else:
            scene = ["image", "--image", args.shinjuku] if args.shinjuku else ["50i"]

        def source(camera=False):
            options = []
            if camera:
                options = ["--camcorder", "--ccd-smear", ".09"] if video else ["--ccd-smear", ".9"]
                if video:
                    options.extend(prepare_video(args, root/"frames.rgb", "camera"))
            run([exe, "--out", root, "--pal03", *scene, *options], check=True)
            if video:
                return root/"cvbs.f32"
            # Only the short synthetic or still-image fixture needs repetition.
            with (root/"input.f32").open("wb") as out:
                cycle = (root/"cvbs.f32").read_bytes()
                for _ in range(5):
                    out.write(cycle)
            return root/"input.f32"

        signal = source()
        for key in modes(args):
            if key == "camera" or (args.shinjuku and key == "ccd"):
                signal = source(camera=True)
            if not video or key not in ("pal", "camera"):
                flags = []
                if key != "pal":
                    flags = ["--vhs", key if key in ("sp", "tracking") else "worn"]
                if key == "repair":
                    flags.append("--compensate")
                player = args.previous.resolve() if key == "original" else exe
                run([player, "--out", root, "--pal03", "replay", "--input", signal, *flags], check=True)
            encode(root, args.out, key, args.frames)


def package(args):
    clips = {}
    for key in modes(args):
        encoded = b64encode((args.out/(key+".webm")).read_bytes()).decode("ascii")
        clips[key] = "data:video/webm;base64,"+encoded
    page = Path(__file__).with_name("gallery.html").read_text(encoding="utf8")
    meta = dict(photo=bool(args.shinjuku), tokyo=bool(args.tokyo), start=args.start, frames=args.frames,
                cameraTest=args.camera_test, lensTest=args.lens_test)
    if args.camera_test or args.lens_test:
        meta["mae"] = {}
        with (args.out/"metrics.csv").open() as stream:
            for row in csv.DictReader(stream):
                if row["frame"] != "all":
                    pair = row["left"]+"/"+row["right"]
                    meta["mae"].setdefault(pair, []).append(round(float(row["mae"]), 3))
    page = page.replace("/*META*/{}", json.dumps(meta))
    (args.out/"index.html").write_text(page.replace("/*CLIPS*/{}", json.dumps(clips)), encoding="utf8")
    print(args.out/"index.html")


if __name__ == "__main__":
    args = arguments()
    args.out.mkdir(parents=True, exist_ok=True)
    if args.camera_test or args.lens_test:
        camera_test(args)
    else:
        render(args)
    package(args)
