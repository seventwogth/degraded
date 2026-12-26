"""Diagnose woven 768x576 RGB24 renders, optionally with the controlled pan."""
import argparse
from pathlib import Path

import numpy as np


def shift(top, bottom):
    """Positive = bottom field is displaced left of top, in output pixels."""
    # Interpolate the top field onto the y grid of the bottom one.
    y = .5*(top[1:-1]+top[2:])
    x = bottom[1:-1,12:-12]
    costs = [np.mean(abs(x-y[:,12+k:-12+k])) for k in range(-11,12)]
    i = int(np.argmin(costs))
    if i in (0,22):
        raise ValueError('motion outside search window')
    a,b,c = costs[i-1:i+2]
    return i-11 + .5*(a-c)/(a-2*b+c+1e-10)


def diagnose(path, pan):
    frames = np.memmap(path, dtype='u1', mode='r').reshape(-1,576,768,3)
    hits, motion = [], []
    for i, rgb in enumerate(frames):
        y = rgb @ np.array([.299,.587,.114], dtype='f')
        # Count local vertical extrema >15 code values beyond both neighbours.
        delta = abs(y[1:-1]-.5*(y[:-2]+y[2:]))-.5*abs(y[:-2]-y[2:])
        mask = delta[:,20:-20] > 15
        hits.append([band.mean()*100 for band in (mask[1:39],mask[63:511],mask[559:573])])
        if pan and i <= 48:
            top, bottom = y[60:510:2], y[61:510:2]
            if i:
                motion.append(-shift(top, prev))
            motion.append(shift(top, bottom))
            prev = bottom
    print(path.name, len(frames), 'extrema %', np.round(np.mean(hits,axis=0),3))
    if pan:
        if len(motion) != 97:
            raise ValueError('need 49 frames of the test pan')
        print('median steps (px)', np.round(np.median(np.reshape(motion[:96],(-1,2)),axis=0),3))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--pan', action='store_true', help='measure the first 48 pairs of the test pan')
    p.add_argument('files', type=Path, nargs='+')
    args = p.parse_args()
    for file in args.files:
        diagnose(file, args.pan)
