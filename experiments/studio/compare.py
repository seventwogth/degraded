"""Compare digital, clipped and HDR paths from the same linear RGB exposures."""
from argparse import ArgumentParser
from base64 import b64encode
from contextlib import nullcontext
import csv
import json
from pathlib import Path
from shutil import rmtree
from subprocess import run
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def source(path, size):
    meta = None
    if size is None:
        meta = json.loads(path.with_suffix('.json').read_text())
        size = meta['width'], meta['height']
        if (meta['fps'] != 50 or meta['shutter_ms'] != 20 or meta['aperture'] != 2
                or meta['format'] != 'linear RGB f32le'):
            raise ValueError('expected linear RGB f32le, 50 Hz, 20 ms and f/2')
    w, h = size
    if min(w, h) < 1:
        raise ValueError('invalid dimensions')
    count, rest = divmod(path.stat().st_size, w*h*12)
    if rest or not count or (count != 1 and count % 2):
        raise ValueError('expected a still or an even number of whole RGB float32 exposures')
    if meta is not None and count != meta['fields']:
        raise ValueError('incomplete render')
    return np.memmap(path, dtype='<f4', mode='r', shape=(count, h, w, 3))


def prepare(frames, tmp):
    # A square pinhole projection (e.g. cvs_itmo lab4) needs black pillars
    # to keep both ceiling lights inside the 4:3 window. Preserve every ray.
    _, h, w, _ = frames.shape
    unit = max((w+3)//4, (h+2)//3)
    x, y = (4*unit-w)//2, (3*unit-h)//2
    padded = (w, h) != (4*unit, 3*unit)
    path = tmp/'hdr.f32' if padded else Path(frames.filename)
    with (path.open('wb') if padded else nullcontext()) as hdr, (tmp/'clip.f32').open('wb') as clip, \
            (tmp/'digital.rgb').open('wb') as digital:
        plane = np.zeros((3*unit, 4*unit, 3), dtype='<f4')
        for rgb in frames:
            if not np.isfinite(rgb).all() or rgb.min() < 0:
                raise ValueError('invalid linear RGB value')
            plane[y:y+h, x:x+w] = rgb
            if padded:
                plane.tofile(hdr)
            np.minimum(plane, 1).tofile(clip)
            # Use the same highlight shoulder and display gamma as scan().
            tone = np.where(plane > .7, 1-.3*np.exp(-np.maximum(plane-.7, 0)/.3), plane)
            proof = Image.fromarray(np.rint(255*tone**(1/2.2)).astype(np.uint8))
            digital.write(proof.resize((768, 576), Image.Resampling.LANCZOS).tobytes())
    return path, (4*unit, 3*unit)


def camera(exe, tmp, key, source_path, size, count):
    out = tmp/key
    run([exe, '--pal03', 'video', '--input', source_path, '--out', out,
         '--input-size', *map(str, size), '--input-fps', '25' if count == 1 else '50',
         '--lens', '--linear-rgb', '--projected', '--gain', '1', '--f-number', '2',
         '--shutter-ms', '20', '--ccd-smear', '.002'], check=True)
    fields = max(count, 2)
    with (out/'lines.csv').open() as stream:
        rows = 0
        for rows, row in enumerate(csv.DictReader(stream), 1):
            i, y = divmod(rows-1, 288)
            if int(row['origin']) != i*480000 or int(row['row']) != 2*y+i%2:
                raise ValueError('wrong PAL field or line order')
        if rows != fields*288:
            raise ValueError('missing PAL lines')
    path = tmp/(key+'.rgb')
    run(['ffmpeg', '-nostdin', '-v', 'error', '-i', out/'fields.png',
         '-pix_fmt', 'rgb24', '-f', 'rawvideo', path], check=True)
    rmtree(out)  # Release the composite recording before the next pass.
    if path.stat().st_size != fields*288*1248*3:
        raise ValueError('unexpected decoded field size')
    return np.memmap(path, mode='r', dtype=np.uint8, shape=(fields, 288, 1248, 3))


def metrics(frames, clipped, hdr, out):
    def summary(i, peak, fraction, hist):
        total = hist.sum()
        return dict(field=i, peak=float(peak), fraction_over_white=float(fraction),
                    mae=float(hist@np.arange(256)/total),
                    p99=int(np.searchsorted(hist.cumsum(), .99*total)),
                    maximum=int(np.flatnonzero(hist)[-1]),
                    fraction_delta_ge_8=float(hist[8:].sum()/total))

    rows = []
    hist = np.zeros(256, dtype=np.int64)
    for i, (a, b) in enumerate(zip(clipped, hdr)):
        original = frames[i % len(frames)]
        over = np.any(original > 1, axis=2).mean()
        delta = np.abs(b.astype(np.int16)-a)
        counts = np.bincount(delta.reshape(-1), minlength=256)
        hist += counts
        rows.append(summary(i+1, original.max(), over, counts))
    total = summary('all', max(r['peak'] for r in rows),
                    np.mean([r['fraction_over_white'] for r in rows]), hist)
    with (out/'metrics.csv').open('w', newline='') as f:
        writer = csv.DictWriter(f, fieldnames=total.keys())
        writer.writeheader()
        writer.writerows(rows+[total])
    print(total, flush=True)
    return rows


def preview(fields, i, still):
    if still:
        image = fields.transpose(1, 0, 2, 3).reshape(576, 1248, 3)
    else:
        # Sensor row pairs are centred at 2*y + parity + 0.5. Interpolate
        # only inside this exposure, keeping all 50 time samples per second.
        row = fields[i].astype(np.uint16)
        up = np.empty((576, 1248, 3), np.uint8)
        parity = i % 2
        for side in (0, 1):
            adj = np.arange(288) + (1 if side else -1)
            up[side::2] = (3*row + row[adj.clip(0, 287)] + 2)//4
        if parity:
            up[1:] = up[:-1]
        image = up
    return Image.fromarray(image).resize((768, 576), Image.Resampling.LANCZOS)


def font(size, bold=False):
    return ImageFont.truetype('DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf', size)


def panel(still, title):
    board = Image.new('RGB', (1920, 720 if still else 992), '#121517')
    d = ImageDraw.Draw(board)
    for i in range(5):
        x = 51+i*9
        d.line((x, 66, x+8, 44), fill='#ff783d', width=5)
    d.text((116, 55), 'DEGRADED', font=font(27, True), anchor='lm')
    d.text((328, 55), title,
           font=font(23), anchor='lm', fill='#b5bdc1')
    d.text((1872, 55), 'PAL 625/50      ·      ПЗС 500 × 576      ·      f/2      ·      20 мс      ·      без VHS',
           font=font(23), anchor='rm', fill='#c6cdd0')
    d.line((48, 99, 1872, 99), fill='#42474b')
    for i, title in enumerate(('Цифровой рендер', 'PAL · свет ограничен белым', 'PAL · полный диапазон')):
        x = 48+616*i
        d.text((x, 144), f'0{i+1}', font=font(21, True), anchor='lm', fill='#ff955f')
        d.text((x+54, 143), title, font=font(30, True), anchor='lm')
        if not still:
            d.text((x, 670), 'Фрагмент  ×2', font=font(21), anchor='lm', fill='#b5bdc1')
    return board


def assemble(board, images, still):
    frame = board.copy()
    for i, image in enumerate(images):
        x = 48+616*i
        frame.paste(image.resize((592, 444), Image.Resampling.LANCZOS), (x, 188))
        if not still:
            detail = image.crop((236, 377, 532, 497)).resize((592, 240), Image.Resampling.BICUBIC)
            frame.paste(detail, (x, 704))
    return frame


def encode(path, dest, size, vp9=False):
    options = (['-c:v', 'libvpx-vp9', '-row-mt', '1', '-cpu-used', '4',
                '-crf', '14', '-b:v', '0'] if vp9 else
               ['-c:v', 'libx264', '-crf', '14', '-preset', 'fast', '-movflags', '+faststart'])
    run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-f', 'rawvideo', '-pixel_format', 'rgb24',
         '-video_size', size, '-framerate', '50', '-i', path, '-an', '-pix_fmt', 'yuv420p',
         '-threads', '6', *options, dest], check=True)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('input', type=Path, help='linear float32 RGB, paired with render.py JSON')
    parser.add_argument('--size', nargs=2, type=int, help='width and height for raw data without JSON')
    parser.add_argument('--title', help='short source label in the comparison')
    parser.add_argument('--out', type=Path, default=Path('degraded-out/studio'))
    args = parser.parse_args()
    frames = source(args.input, args.size)
    still = len(frames) == 1
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=out) as folder:
        tmp = Path(folder)
        path, size = prepare(frames, tmp)
        clipped = camera(args.exe.resolve(), tmp, 'clip', tmp/'clip.f32', size, len(frames))
        (tmp/'clip.f32').unlink()
        hdr = camera(args.exe.resolve(), tmp, 'hdr', path, size, len(frames))
        rows = metrics(frames, clipped, hdr, out)
        digital = np.memmap(tmp/'digital.rgb', mode='r', dtype=np.uint8,
                            shape=(len(frames), 576, 768, 3))
        board = panel(still, args.title or ('ЛИНЕЙНЫЙ ВХОД' if args.size else 'D–72   /   СТУДИЯ'))
        with (tmp/'panels.rgb').open('wb') as panels, (tmp/'atlas.rgb').open('wb') as atlas, \
                (tmp/'camera.rgb').open('wb') as video:
            for i, frame in enumerate(digital):
                left = preview(clipped, i, still)
                right = preview(hdr, i, still)
                images = [Image.fromarray(frame), left, right]
                comparison = assemble(board, images, still)
                if i == 0:
                    comparison.save(out/'preview.png')
                    right.save(out/'hdr.png')
                if still:
                    return
                video.write(right.tobytes())
                panels.write(comparison.tobytes())
                # Four tiles in a single stream share a presentation timestamp.
                diff = np.abs(np.asarray(right, dtype=np.int16)-np.asarray(left))
                images.append(Image.fromarray(np.minimum(12*diff, 255).astype(np.uint8)))
                tiles = Image.new('RGB', (1536, 1152))
                for j, picture in enumerate(images):
                    tiles.paste(picture, (768*(j%2), 576*(j//2)))
                atlas.write(tiles.tobytes())
        encode(tmp/'camera.rgb', out/'hdr.mp4', '768x576')
        encode(tmp/'panels.rgb', out/'compare.mp4', '1920x992')
        encode(tmp/'atlas.rgb', tmp/'atlas.webm', '1536x1152', True)
        template = Path(__file__).with_name('gallery.html').read_text()
        data = b64encode((tmp/'atlas.webm').read_bytes()).decode()
        page = template.replace('/*FIELDS*/[]', json.dumps(rows)).replace('/*VIDEO*/', data)
        (out/'index.html').write_text(page)


if __name__ == '__main__':
    main()
