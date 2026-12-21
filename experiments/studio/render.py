"""Ray trace 50 distinct 20 ms exposures per second; no display transform."""
from argparse import ArgumentParser
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import time

import numpy as np
from PIL import Image
import OpenEXR
import Imath


def read_exr(path, width):
    f = OpenEXR.InputFile(str(path))
    try:
        window = f.header()['dataWindow']
        size = window.max.x-window.min.x+1, window.max.y-window.min.y+1
        if size != (width, width*3//4):
            raise ValueError(f'unexpected EXR resolution {size}')
        rgb = np.stack([np.frombuffer(c, dtype=np.float32) for c in
                        f.channels(['R','G','B'], Imath.PixelType(Imath.PixelType.FLOAT))], axis=1)
        if not np.isfinite(rgb).all():
            raise ValueError(f'nonfinite radiance in {path}')
        # Denoising can undershoot at an edge. There is no upper clamp.
        return np.maximum(rgb.reshape(size[1],size[0],3), 0).astype('<f4', copy=False)
    finally:
        f.close()


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('--width', type=int, default=768)
    parser.add_argument('--frames', type=int, default=200, help='even number of exposures at 50 Hz')
    parser.add_argument('--samples', type=int, default=16)
    parser.add_argument('--device', choices=['CPU','OPTIX','CUDA','HIP','METAL'], default='CPU')
    parser.add_argument('--still', type=int, help='one frame, 1-based, for lighting tests')
    parser.add_argument('--resume', action='store_true', help='continue an interrupted studio.part')
    parser.add_argument('--blend', type=Path, help='also save the editable Cycles scene')
    args = parser.parse_args()
    if args.resume and args.still is not None:
        parser.error('--resume applies to sequences only')
    if (args.width < 32 or args.width%8 or args.frames < 2 or args.frames%2 or args.samples<1
            or (args.still is not None and not 1<=args.still<=args.frames)):
        parser.error('width must be a multiple of 8, frames even, samples positive, still in range')
    # Load Cycles only in the scene process. No Blender dependency for the CLI.
    import bpy
    import deck
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    scene = deck.build(args.frames,args.width,args.samples,args.device)
    if args.blend:
        args.blend.parent.mkdir(parents=True,exist_ok=True)
        scene.render.filepath='//studio/frame-'
        bpy.ops.wm.save_as_mainfile(filepath=str(args.blend.resolve()),compress=True)
    first, last = (args.still, args.still) if args.still else (1, args.frames)
    base = f'still-{first:04d}' if args.still else 'studio'
    part = out/(base+'.part')
    checkpoint = part.with_suffix('.part.json')
    meta = dict(width=args.width,height=args.width*3//4,fields=last-first+1,fps=50,
                shutter_ms=20,aperture=2,focal_mm=4.1,sensor_mm=[3.6,2.7],
                samples=args.samples,device=args.device,cycles=bpy.app.version_string,
                scene=hashlib.sha256(Path(deck.__file__).read_bytes()).hexdigest(),
                format='linear RGB f32le')
    peak = 0.
    stride = meta['width']*meta['height']*12
    if args.resume:
        if not part.is_file() or not checkpoint.is_file() or json.loads(checkpoint.read_text()) != meta:
            parser.error('expected a partial sequence with matching scene and render settings')
        completed = part.stat().st_size//stride
        if completed > last:
            parser.error('partial sequence is longer than the requested render')
        with part.open('rb') as saved:
            for _ in range(completed):
                rgb = np.fromfile(saved, dtype='<f4', count=stride//4)
                if not np.isfinite(rgb).all() or rgb.min() < 0:
                    parser.error('invalid radiance in checkpoint')
                peak = max(peak, float(rgb.max()))
        first += completed
    else:
        part.write_bytes(b'')
        checkpoint.write_text(json.dumps(meta,indent=2)+'\n')
    start = time.monotonic()
    with tempfile.TemporaryDirectory(dir=out) as tmp, part.open('r+b') as raw:
        if args.resume:
            raw.seek((first-1)*stride)
            raw.truncate()  # Discard a partial last exposure.
        exr = Path(tmp)/'linear.exr'
        scene.render.filepath=str(exr)
        for i in range(first,last+1):
            scene.frame_set(i)
            bpy.ops.render.render(write_still=True)
            rgb = read_exr(exr,args.width)
            rgb.tofile(raw)
            peak=max(peak,float(rgb.max()))
            if i==first or i==last or i%10==0:
                print(f'Exposure {i}/{last}, peak {rgb.max():.2f}, mean {rgb.mean():.4f}, '
                      f'{(time.monotonic()-start)/(i-first+1):.2f} s/field',file=sys.stderr,flush=True)
            if args.still:
                # Contact proof only. Degraded reads the float file above.
                preview=np.where(rgb>.7,1-.3*np.exp(-np.maximum(rgb-.7,0)/.3),rgb)
                Image.fromarray(np.rint(preview**(1/2.2)*255).astype(np.uint8)).save(out/(base+'.png'))
    part.replace(out/(base+'.f32'))
    meta['peak'] = peak
    (out/(base+'.json')).write_text(json.dumps(meta,indent=2)+'\n')
    checkpoint.unlink()


if __name__=='__main__':
    main()
