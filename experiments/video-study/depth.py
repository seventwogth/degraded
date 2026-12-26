"""Estimate relative inverse depth per shot of a progressive RGB24 sequence."""
import argparse
from pathlib import Path
import sys
import time

import numpy as np


def normalize(depth):
    """Use one robust scale across the whole shot, never a per-frame stretch."""
    if not np.isfinite(depth).all():
        raise ValueError('non-finite model output')
    low, high = np.percentile(depth[:, ::3, ::3], [1, 99])
    if high <= low:
        return np.zeros_like(depth)
    return np.clip((depth-float(low))/float(high-low), 0, 1)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('rgb', type=Path)
    p.add_argument('output', type=Path, help='new file of little-endian uint16 frames, white is near')
    p.add_argument('--repo', type=Path, required=True, help='official Video-Depth-Anything checkout')
    p.add_argument('--weights', type=Path, required=True, help='relative video_depth_anything_vits.pth')
    p.add_argument('--size', type=int, nargs=2, required=True, metavar=('WIDTH', 'HEIGHT'))
    p.add_argument('--fps', type=float, required=True)
    p.add_argument('--input-size', type=int, default=252, help='short side for inference, multiple of 14')
    p.add_argument('--cuts', type=int, nargs='*', default=[], help='zero-based starts of subsequent shots')
    p.add_argument('--device', choices=['cpu','cuda'], default='cpu')
    args = p.parse_args()
    w, h = args.size
    if min(w, h, args.input_size) < 1 or args.input_size % 14 or not 0 < args.fps <= 1000:
        p.error('invalid size or frame rate')
    count, extra = divmod(args.rgb.stat().st_size, 3*w*h)
    bounds = [0, *args.cuts, count]
    if extra or any(a >= b for a, b in zip(bounds, bounds[1:])):
        p.error('expected whole RGB24 frames and increasing cuts inside the clip')
    sys.path.insert(0, str(args.repo.resolve()))
    import cv2
    import torch
    from video_depth_anything.video_depth import VideoDepthAnything

    model = VideoDepthAnything(encoder='vits', features=64, out_channels=[48, 96, 192, 384])
    model.load_state_dict(torch.load(args.weights, map_location='cpu', weights_only=True), strict=True)
    model.to(args.device).eval()
    video = np.memmap(args.rgb, dtype='u1', mode='r', shape=(count, h, w, 3))
    scale = args.input_size/min(w, h)
    dims = tuple(max(1, round(n*scale/14))*14 for n in (w, h))
    start = time.monotonic()
    with args.output.open('xb') as out, torch.inference_mode():
        for a, b in zip(bounds, bounds[1:]):
            frames = np.stack([cv2.resize(frame, dims, interpolation=cv2.INTER_AREA) for frame in video[a:b]])
            raw, _ = model.infer_video_depth(frames, args.fps, input_size=args.input_size,
                                             device=args.device, fp32=True)
            for plane in normalize(raw):
                enlarged = cv2.resize(plane, (w, h), interpolation=cv2.INTER_LINEAR)
                np.rint(enlarged*65535).astype('<u2').tofile(out)
            out.flush()
            print(f'{a}..{b-1}   {time.monotonic()-start:.1f}s', flush=True)


if __name__ == '__main__':
    main()
