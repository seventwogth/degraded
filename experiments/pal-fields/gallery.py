"""Render PAL-03 outputs, then package a local viewer with embedded PNGs."""
import argparse
import base64
import json
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('exe', type=Path)
parser.add_argument('--out', type=Path, default=Path('degraded-out/pal03'))
parser.add_argument('--shinjuku', type=Path, help='Basile Morin Shinjuku source PNG')
args = parser.parse_args()
args.out.mkdir(exist_ok=True, parents=True)


def render(name, *options):
    folder = args.out/name
    subprocess.run([args.exe.resolve(), '--out', folder, '--pal03', *options], check=True)
    return folder


def png(path):
    return 'data:image/png;base64,'+base64.b64encode(path.read_bytes()).decode('ascii')


render('black', 'black')
scenes = {'50i': ['50i'], '25p': ['25p']}
if args.shinjuku:
    scenes['Синдзюку'] = ['image', '--image', args.shinjuku]
data = {}
for scene, options in scenes.items():
    key = 'photo' if scene == 'Синдзюку' else scene
    full = render(key, *options, '--display')
    data[scene] = {name: png(full/(name+'.png'))
                   for name in ['crt', 'quantized', 'bayer', 'floyd', 'ascii']}
    for duration in (20, 10):
        root = render(f'{key}-{duration}', 'replay', '--input', full/'cvbs.f32',
                      '--exposure-ms', str(duration))
        data[scene][str(duration)] = png(root/'crt.png')

html = Path(__file__).with_name('gallery.html').read_text(encoding='utf8')
(args.out/'index.html').write_text(html.replace('/*IMAGES*/{}', json.dumps(data)), encoding='utf8')
print(args.out/'index.html')
