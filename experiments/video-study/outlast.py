"""Measure the 1310x1080, 24 fps OUTLAST reference without decoding audio."""
import argparse
import csv
import json
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image

COUNT = 3144
WIDTH, HEIGHT = 328, 270
HEADERS = ('frame seconds Ymean dark_pct bright_pct delta1 delta2 Rmean Gmean Bmean '
           'even odd even_minus_odd stripe_x stripe_width even_prev even_next odd_prev odd_next even_mix odd_mix').split()


def decode(args, native):
    shape = (1080, 1310) if native else (HEIGHT, WIDTH, 3)
    filters = 'extractplanes=y' if native else 'scale=328:270:flags=area:in_color_matrix=bt709'
    cmd = [args.ffmpeg, '-v', 'error', '-i', args.video, '-an', '-vf', filters,
           '-pix_fmt', 'gray' if native else 'rgb24', '-fps_mode', 'passthrough',
           '-f', 'rawvideo', '-']
    size = int(np.prod(shape))
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        try:
            for i in range(COUNT):
                buf = proc.stdout.read(size)
                if len(buf) != size:
                    raise ValueError(f'Incomplete frame {i}. Check input format and duration.')
                yield i, np.frombuffer(buf, np.uint8).reshape(shape)
            if proc.stdout.read(1) or proc.wait():
                raise ValueError('Unexpected frame count or decoder failure')
        finally:
            if proc.poll() is None:
                proc.kill()


class Pages:
    """Store 48 previews per sheet for offline single-frame inspection."""
    def __init__(self, out, name, mode, width):
        self.folder = out / name
        self.folder.mkdir(exist_ok=True)
        self.mode, self.width = mode, width

    def add(self, i, image):
        if i % 48 == 0:
            self.sheet = Image.new(self.mode, (6*self.width, 8*HEIGHT))
        self.sheet.paste(image, (i % 6*self.width, i % 48//6*HEIGHT))
        if i % 48 == 47 or i == COUNT-1:
            self.sheet.save(self.folder / f'{i//48}.jpg', quality=90, subsampling=0)


def brightness(args):
    pages = Pages(args.out, 'pages', 'RGB', WIDTH)
    rows = []
    prev = prev2 = None
    for i, rgb in decode(args, False):
        pages.add(i, Image.fromarray(rgb))
        r, g, b = rgb.astype(np.float32).transpose(2, 0, 1)
        y = .2126*r + .7152*g + .0722*b
        rows.append([i, i/24, y.mean(), (y < 32).mean()*100, (y >= 235).mean()*100,
                     None if prev is None else np.abs(y-prev).mean(),
                     None if prev2 is None else np.abs(y-prev2).mean(),
                     r.mean(), g.mean(), b.mean()])
        prev2, prev = prev, y
    return rows


def native_metrics(args, rows):
    pages = Pages(args.out, 'lines', 'L', 2*WIDTH)
    prev = prev2 = None
    for i, y in decode(args, True):
        pair = Image.new('L', (2*WIDTH, HEIGHT))
        for k in (0, 1):
            pair.paste(Image.fromarray(y[k::2]).resize((WIDTH, HEIGHT)), (k*WIDTH, 0))
        pages.add(i, pair)
        means = y.mean(axis=1)
        even, odd = means[::2].mean(), means[1::2].mean()
        x = width = None
        if 598 <= i <= 612 and i % 2 == 0:
            profile = y[:240].mean(axis=0)
            x = 300 + int(profile[300:420].argmax())
            baseline = np.median(profile[x-35:x+36])
            width = int((profile[x-25:x+26] > (baseline+profile[x])/2).sum())
        rows[i].extend([even, odd, even-odd, x, width] + [None]*6)
        if i-1 in (3081, 3085, 3089, 3093):
            errors, mixed = [], []
            for k in (0, 1):
                current = prev[k::2].astype(np.float32)
                errors.extend(np.abs(current-other[k::2]).mean() for other in (prev2, y))
                midpoint = (prev2[k::2].astype(np.float32) + y[k::2]) / 2
                mixed.append(np.abs(current-midpoint).mean())
            rows[i-1][-6:] = errors + mixed
        prev2, prev = prev, y


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('video', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--ffmpeg', default='ffmpeg')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    rows = brightness(args)
    native_metrics(args, rows)
    data = [[row[0]] + [None if v is None else round(float(v), 4) for v in row[1:]]
            for row in rows]
    with (args.out / 'frames.csv').open('w', newline='', encoding='utf-8') as f:
        writer = csv.writer(f)
        writer.writerow(HEADERS)
        writer.writerows(data)
    template = Path(__file__).with_suffix('.html').read_text(encoding='utf-8')
    (args.out / 'index.html').write_text(template.replace('/* DATA */', json.dumps(data)),
                                        encoding='utf-8')


if __name__ == '__main__':
    main()
