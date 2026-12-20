"""Measure the opening title in the 640x360, 25 fps release. Print CSV."""
import argparse
import csv
import json
import subprocess
import sys

import numpy as np

W, H = 640, 360
BOXES = {
    "E_top": (20, 135, 51, 121),
    "E_mid": (20, 135, 124, 188),
    "O_top": (270, 370, 65, 130),
    "B1_top": (375, 496, 42, 120),
    "B2_top": (500, 620, 52, 134),
}


def contact_sheet(video, path):
    """Keep the source timestamps on a static contact sheet without flashing."""
    rows = [
        ([433, 435, 447, 449, 454, 457, 459, 468], "crop=160:264:0:38"),
        ([520, 522, 525, 527, 531, 534, 540, 550], "crop=160:264:240:38"),
        ([568, 614, 654, 655], "scale=320:180"),
    ]
    filters = ["[0:v]trim=end_frame=656,setpts=N/(25*TB),split=3[a][b][c]"]
    for label, (ids, geometry) in zip("abc", rows):
        select = "+".join(f"eq(n,{k})" for k in ids)
        filters.append(
            f"[{label}]select='{select}',{geometry},pad=iw:ih+32:0:32:color=0x0d1825,"
            r"drawtext=font='DejaVu Sans':text='№%{eif\:round(25*t)\:d}   "
            r"%{eif\:floor(t)\:d}.%{eif\:mod(round(t*100)\,100)\:d\:2} s':fontsize=15:"
            f"fontcolor=0x9ce8e3:x=12:y=7,tile={len(ids)}x1[{label}out]"
        )
    filters.append("[aout][bout][cout]vstack=inputs=3[grid]")
    subprocess.run([
        "ffmpeg", "-v", "error", "-n", "-i", video, "-filter_complex",
        ";".join(filters), "-map", "[grid]", "-frames:v", "1", path,
    ], check=True)


def measure(video, output):
    probe = subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=width,height,avg_frame_rate", "-of", "json", video,
    ])
    info = json.loads(probe)["streams"][0]
    if (info["width"], info["height"], info["avg_frame_rate"]) != (W, H, "25/1"):
        raise ValueError("Expected the 640x360, 25 fps release")
    writer = csv.writer(output, lineterminator="\n")
    writer.writerow(["frame", "seconds", "delta1", "delta2", *BOXES, "E_xmin", "E_xmax"])
    previous = []
    # Decode from the beginning and keep the presentation order, without seeking.
    with subprocess.Popen([
        "ffmpeg", "-v", "error", "-i", video, "-map", "0:v:0", "-vf",
        "trim=start_frame=398:end_frame=661", "-fps_mode", "passthrough",
        "-f", "rawvideo", "-pix_fmt", "rgb24", "-",
    ], stdout=subprocess.PIPE) as decoder:
        for k in range(398, 661):
            raw = decoder.stdout.read(H*W*3)
            if len(raw) != H*W*3:
                raise ValueError(f"Incomplete frame {k}")
            rgb = np.frombuffer(raw, np.uint8).reshape(H, W, 3).astype(np.int16)
            if k >= 400:
                delta = [f"{np.abs(rgb-old).mean():.6f}" for old in reversed(previous)]
                mask = rgb.min(axis=2) >= 180
                counts = [mask[y0:y1, x0:x1].sum() for x0, x1, y0, y1 in BOXES.values()]
                x0, x1, y0, y1 = BOXES["E_top"]
                xs = x0 + np.nonzero(mask[y0:y1, x0:x1])[1]
                bounds = [xs.min(), xs.max()] if xs.size else ["", ""]
                writer.writerow([k, f"{k/25:.2f}", *delta, *counts, *bounds])
            previous = [*previous[-1:], rgb]
        if decoder.wait():
            raise RuntimeError("FFmpeg could not decode the title")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("video")
    parser.add_argument("--sheet", metavar="OUTPUT.png", help="also export a local contact sheet")
    args = parser.parse_args()
    measure(args.video, sys.stdout)
    if args.sheet:
        contact_sheet(args.video, args.sheet)
