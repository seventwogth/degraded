"""Compare 7-bar PAL captures. Input is one full-frame DdD PNG and CLI field stacks."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image


def pattern():
    rgb = np.array([[1,1,1], [1,1,0], [0,1,1], [0,1,0], [1,0,1], [1,0,0], [0,0,1]], 'u1')
    return np.repeat(191*rgb, 110, axis=0)[None, 1:-1].repeat(576, axis=0)


def yuv(rgb):
    r, g, b = rgb.astype(float).transpose(2, 0, 1)
    y = .299*r + .587*g + .114*b
    return np.stack([y, .564*(b-y), .713*(r-y)], axis=-1)


def crossing(profile, level, centre):
    candidates, = np.where((profile[:-1] < level) & (profile[1:] >= level))
    if not candidates.size:
        raise ValueError('missing crossing')
    i = candidates[np.argmin(abs(candidates-centre))]
    return i + (level-profile[i])/(profile[i+1]-profile[i])


def edge(profile, x, rate):
    # Work in native samples. Estimate plateaux well away from either edge.
    x = round(x)
    a, b = round(1.5*rate), round(2.5*rate)
    block = profile[x-b:x+b]
    left, right = block[:b-a].mean(0), block[-(b-a):].mean(0)
    delta = right-left
    if profile.ndim == 1:
        curve = (block-left)/delta
        mid = crossing(curve, .5, b)
        return (crossing(curve, .9, mid)-crossing(curve, .1, mid))*1000/rate
    y = (block[:,0]-left[0])/delta[0]
    c = (block[:,1:]-left[1:]) @ delta[1:] / (delta[1:]@delta[1:])
    result = []
    for curve in (y, c):
        mid = crossing(curve, .5, b)
        lo = crossing(curve, .1, mid)
        hi = crossing(curve, .9, mid)
        result.extend([(hi-lo)*1000/rate, (mid-b)*1000/rate])
    return result


def probe(path, fields):
    pairs = np.memmap(path, dtype='=f4', mode='r').reshape(24, 288, 1248, 2)
    # Confirm that a second decode of playback.f32 reproduces fields.png.
    diffs = []
    for rgb, decoded in zip(fields.reshape(24, 288, 1248, 3), pairs):
        diffs.append(abs(yuv(rgb)[:,:,0]-decoded[:,:,1]).mean())
    if max(diffs) > .02:
        raise ValueError('luma probe and fields.png disagree')
    profiles = pairs[4:,32:160].mean(axis=1, dtype=float)
    widths = np.array([[[edge(channel, 1248*k/7, 24.) for k in range(1,7)]
                        for channel in field.T] for field in profiles])
    before, after = np.median(widths.reshape(10,2,2,6).mean(axis=1), axis=0)
    return dict(pre_rgb_ns=before.tolist(), post_rgb_ns=after.tolist(),
                max_field_mae=max(diffs))


def measure(image, reference):
    # Reference first active bar around x=157. Only central 256 active rows,
    # starting 64 rows below the beginning of the colour bars.
    origin, width, rate = (157, 946, 17.734475) if reference else (0, 1248, 24.)
    start = 107 if reference else 64
    data = yuv(image[start:start+256])
    edges = np.array([[edge(field.mean(0), origin+width*k/7, rate)
                       for k in range(1, 7)] for field in (data[::2], data[1::2])])
    # Sample only the neutral bar. Remove the fixed column mean before
    # measuring line offsets. No temporal noise inference from a still.
    centre = round(origin + width/14)
    half = round(1.65*rate)
    grey = data[:, centre-half:centre+half, 0]
    residual = grey-grey.mean(0)
    med = lambda x: float(np.median(x))
    return dict(y_ns=med(edges[:,:,0]), uv_ns=med(edges[:,:,2]),
                uv_lag_ns=med(edges[:,:,3]-edges[:,:,1]),
                grey_mean=grey.mean(), grey_sd=residual.std(),
                row_sd=residual.mean(axis=1).std(),
                row_fraction=residual.mean(axis=1).var()/residual.var() if residual.var() else None,
                y_by_edge_ns=edges[:,:,0].mean(0).tolist(),
                uv_by_edge_ns=edges[:,:,2].mean(0).tolist())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--generate', action='store_true')
    parser.add_argument('--headroom', action='store_true', help='generate with RGB levels 20 and 170')
    parser.add_argument('--reference', type=Path, help='full-frame DdD 2021 PNG')
    args = parser.parse_args()
    root = args.folder
    if args.generate:
        root.mkdir(parents=True, exist_ok=True)
        data = pattern()
        if args.headroom:
            data = np.where(data > 0, 170, 20).astype('u1')
        with (root/'chart.rgb').open('xb') as f:
            for _ in range(12):
                data.tofile(f)
        return
    if args.headroom:
        parser.error('--headroom requires --generate')
    with Image.open(args.reference or root/'bars.png') as im:
        if im.size != (1112, 624):
            parser.error('use the full DdD 2021 export')
        result = {'capture': measure(np.asarray(im.convert('RGB')), True)}
    for mode in ('pal', 'sp', 'worn'):
        with Image.open(root/mode/'fields.png') as im:
            fields = np.asarray(im).reshape(12, 2, 288, 1248, 3)
        frames = fields.transpose(0, 2, 1, 3, 4).reshape(12, 576, 1248, 3)
        measurements = [measure(frame, False) for frame in frames[2:]]
        result[mode] = {key: np.median([v[key] for v in measurements], axis=0).tolist()
                        for key in measurements[0] if measurements[0][key] is not None}
        path = root/mode/'luma.f32'
        if path.exists():
            result[mode].update(probe(path, fields))
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == '__main__':
    main()
