"""Convert progressive RGB24 frames to a soft, single-channel Sobel mask."""
import argparse
from pathlib import Path

import numpy as np


def edge_mask(rgb, floor=10., ceiling=100.):
    """A vertical or horizontal step of 'ceiling' code values reaches white."""
    y = rgb @ np.array([.299, .587, .114], dtype=np.float32)
    p = np.pad(y, 1, mode='edge')
    dx = p[:, 2:] - p[:, :-2]
    dy = p[2:] - p[:-2]
    gx = (dx[:-2] + 2*dx[1:-1] + dx[2:]) * .25
    gy = (dy[:, :-2] + 2*dy[:, 1:-1] + dy[:, 2:]) * .25
    strength = np.hypot(gx, gy)
    return np.rint(np.clip((strength-floor)/(ceiling-floor), 0, 1)*255).astype(np.uint8)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='raw RGB24 file')
    parser.add_argument('output', type=Path, help='new raw gray8 file, same dimensions and frame rate')
    parser.add_argument('--size', type=int, nargs=2, required=True, metavar=('WIDTH', 'HEIGHT'))
    parser.add_argument('--floor', type=float, default=10.)
    parser.add_argument('--ceiling', type=float, default=100.)
    args = parser.parse_args()
    w, h = args.size
    if min(w, h) < 1 or not 0 <= args.floor < args.ceiling <= 255:
        parser.error('use positive dimensions and 0 <= floor < ceiling <= 255')
    frames, extra = divmod(args.source.stat().st_size, 3*w*h)
    if not frames or extra:
        parser.error('expected whole RGB24 frames')
    with args.source.open('rb') as src, args.output.open('xb') as dest:
        for _ in range(frames):
            rgb = np.fromfile(src, dtype=np.uint8, count=3*w*h).reshape(h, w, 3)
            edge_mask(rgb, args.floor, args.ceiling).tofile(dest)


if __name__ == '__main__':
    main()
