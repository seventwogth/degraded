"""Offline Degraded pipeline. Decode media at source resolution, then run the C signal path."""
from argparse import Action, ArgumentParser
from fractions import Fraction
import json
import math
from pathlib import Path
import random
import secrets
import shutil
import subprocess
import sys
import tempfile

import numpy as np

import reel
import sound


ROOT = Path(__file__).resolve().parents[1]
FFMPEG = ['ffmpeg', '-nostdin', '-v', 'error', '-y']
STILLS = {'.png', '.jpg', '.jpeg', '.bmp', '.tif', '.tiff', '.exr', '.hdr'}
DEGRADED = dict(source_height=256, sensor_noise=1., drift=1., lag=.18)
DETAIL = ('detail_h', 'detail_v', 'detail_radius')


class TapeEdit(Action):
    """Keep erase and overwrite passes in command-line order."""
    def __call__(self, parser, namespace, values, option_string=None):
        edits = getattr(namespace, self.dest) or []
        edits.append([option_string, *values])
        setattr(namespace, self.dest, edits)


def seed_value(s):
    if s == 'random':
        return secrets.randbits(32)
    seed = int(s)
    if not 0 <= seed <= 0xffffffff:
        raise ValueError('expected uint32 or random')
    return seed


def select_take(a):
    if a.seed is None:
        a.seed = secrets.randbits(32) if a.degrade or a.randomize else 1
    if a.vhs != 'off':
        if a.randomize:
            transport = random.Random(a.seed ^ 0x9f8e3bd1)
            lo, hi = (.72, 1.22) if a.vhs == 'sp' else (1., 1.55)
            strength = round(transport.uniform(lo, hi), 3)
            rate = round(transport.uniform(1.4, 3.6), 3)
        else:
            strength = (.95 if a.vhs == 'sp' else 1.25) if a.degrade else int(a.event_rate is not None)
            rate = 2.4
        if a.instability is None:
            a.instability = strength
        if a.event_rate is None:
            a.event_rate = rate if a.instability else 0
        if a.degrade and not a.randomize and a.instability and a.tape_seed is None:
            a.tape_seed = random.Random(a.seed ^ 0x603dae37).getrandbits(32)
    if not (a.degrade or a.randomize):
        return
    profile = DEGRADED
    if a.randomize:
        # Select the hardware once per take. Draw both IDs even if one
        # was given, so pinning the device cannot change the tape.
        rng = random.Random(a.seed)
        device, tape = rng.getrandbits(32), rng.getrandbits(32)
        if a.device_seed is None:
            a.device_seed = device
        if a.vhs != 'off' and a.tape_seed is None:
            a.tape_seed = tape
        camera = random.Random(a.device_seed)
        # Skip the former five-way height draw to preserve noise/drift/lag for existing devices.
        camera.randrange(5)
        profile = dict(sensor_noise=round(camera.uniform(.55, 1.9), 3),
                       drift=round(camera.uniform(.4, 1.8), 3),
                       lag=round(camera.uniform(.03, .34), 3))
        if a.vhs != 'off' and a.dropouts is None:
            limits = (.02, .25) if a.vhs == 'sp' else (.6, 3.6)
            a.dropouts = round(random.Random(a.tape_seed).uniform(*limits), 3)
    for key, value in profile.items():
        if getattr(a, key) is None:
            setattr(a, key, value)
    if a.vhs in ('worn', 'tracking') and a.dropouts is None:
        a.dropouts = 4/3


def probe(path):
    raw = subprocess.check_output(['ffprobe', '-v', 'error', '-select_streams', 'v:0',
        '-show_entries', 'stream=width,height,avg_frame_rate,r_frame_rate,color_transfer,'
                         'color_space,color_range,pix_fmt,field_order:stream_side_data=rotation',
        '-of', 'json', path])
    streams = json.loads(raw)['streams']
    if not streams:
        raise ValueError(f'no video or image in {path}')
    s = streams[0]
    if any(int(item.get('rotation', 0)) % 180 for item in s.get('side_data_list', [])):
        s['width'], s['height'] = s['height'], s['width']
    return s


def decode(paths, dest, size, linear, filters, limit, start):
    # OpenEXR and Radiance decode directly to floating-point planes.
    # Interleave G,B,R -> R,G,B without a display transform or 8-bit round trip.
    width, height = size
    fmt = 'gbrpf32le' if linear else 'rgb24'
    stride = width*height*(12 if linear else 3)
    with dest.open('wb') as output:
        for i, path in enumerate(paths):
            if i:
                s = probe(path)
                if (s['width'], s['height']) != size:
                    raise ValueError(f'inconsistent dimensions in {path}')
            cmd = [*FFMPEG]
            if start:
                cmd.extend(['-ss', str(start)])
            cmd += ['-i', path, '-map', '0:v:0', '-an', '-fps_mode', 'passthrough']
            if limit:
                cmd.extend(['-frames:v', str(limit)])
            if filters:
                cmd.extend(['-vf', ','.join(filters)])
            cmd.extend(['-pix_fmt', fmt, '-f', 'rawvideo', 'pipe:1'])
            if not linear:
                subprocess.run(cmd, stdout=output, check=True)
                continue
            with subprocess.Popen(cmd, stdout=subprocess.PIPE) as decoder:
                while data := decoder.stdout.read(stride):
                    if len(data) != stride:
                        raise ValueError('incomplete floating-point frame')
                    gbr = np.frombuffer(data, dtype='<f4').reshape(3, -1)
                    if not np.isfinite(gbr).all():
                        raise ValueError('non-finite scene light')
                    rgb = np.maximum(gbr[[2, 0, 1]].T, 0).astype('<f4', copy=False)
                    rgb.tofile(output)
                if decoder.wait():
                    raise ValueError(f'FFmpeg failed to decode {path}')


def video_filters(info, args):
    order = args.field_order
    if order == 'auto':
        # A container's storage order can differ from the decoded picture.
        # Trust the actual frame flags and let separatefields honour them.
        data = subprocess.check_output(['ffprobe', '-v', 'error', '-select_streams', 'v:0',
            '-read_intervals', '%+#8', '-show_entries', 'frame=interlaced_frame,top_field_first',
            '-of', 'json', args.input])
        frames = json.loads(data).get('frames', [])
        modes = {('tff' if f.get('top_field_first') else 'bff') if f.get('interlaced_frame')
                 else 'progressive' for f in frames}
        if len(modes)>1:
            raise ValueError('mixed field orders, specify --field-order')
        if not modes and info.get('field_order') in ('tt','tb','bb','bt'):
            raise ValueError('cannot identify decoded field order, specify --field-order')
        order = next(iter(modes), 'progressive')
    filters = []
    matrix, levels = info.get('color_space'), info.get('color_range')
    if info.get('pix_fmt', '').startswith(('yuv', 'nv', 'p0')):
        matrices = {'bt709':'bt709', 'bt470bg':'bt601', 'smpte170m':'bt601',
                    'bt2020nc':'bt2020', 'smpte240m':'smpte240m'}
        if matrix not in (None, 'unknown', *matrices) or levels not in (None, 'unknown', 'tv', 'pc'):
            raise ValueError(f'unsupported video matrix or range: {matrix}, {levels}')
        # Honour explicit YUV tags, leave untagged sources to FFmpeg.
        if matrix in matrices or levels in ('tv', 'pc') or order != 'progressive':
            opts = ['out_range=pc']
            if matrix in matrices:
                opts.append('in_color_matrix='+matrices[matrix])
            if levels in ('tv', 'pc'):
                opts.append('in_range='+levels)
            if order != 'progressive':
                opts.append('interl=1')
            filters += ['scale='+':'.join(opts), 'format=rgb24']
    if order != 'progressive':
        if (info['height'] % 2 or args.depth or args.input_fps or
                info.get('avg_frame_rate') != '25/1' or
                any(int(d.get('rotation', 0)) for d in info.get('side_data_list', []))):
            raise ValueError('interlaced input requires unrotated 25 fps, even height, no depth or fps override')
        # Repeat rows within a field. Never borrow a different motion phase.
        if args.field_order != 'auto':
            filters.append('setfield='+order)
        filters += ['separatefields', 'scale=iw:2*ih:flags=neighbor']
    return order, filters


def prepare(args, tmp):
    path = args.input.resolve()
    ext = path.suffix.lower()
    dest = tmp/'input.raw'
    directory = path.is_dir()
    still = not directory and ext in STILLS
    raw = not directory and ext in ('.f32', '.rgb')
    args.source_info = {}
    if not raw and (args.input_size or args.linear_rgb):
        raise ValueError('--input-size and --linear-rgb apply to raw RGB files')
    if args.start and (raw or directory or still):
        raise ValueError('--start applies to video files')
    if raw:
        # The studio renderer also writes the camera dimensions and time base.
        sidecar = path.with_suffix('.json')
        meta = json.loads(sidecar.read_text()) if sidecar.exists() else {}
        size = args.input_size or (meta.get('width'), meta.get('height'))
        if not all(isinstance(v, int) and v > 0 for v in size):
            raise ValueError('raw input requires --input-size WIDTH HEIGHT or a JSON sidecar')
        fps = args.input_fps or meta.get('fps', 50)
        if not isinstance(fps, (int,float)) or not 1 <= fps <= 1000:
            raise ValueError('invalid fps in raw metadata')
        linear = ext == '.f32' or args.linear_rgb or meta.get('format') == 'linear RGB f32le'
        if meta.get('format') and meta['format'] != 'linear RGB f32le':
            raise ValueError('unsupported raw format')
        stride = size[0]*size[1]*(12 if linear else 3)
        count, rest = divmod(path.stat().st_size, stride)
        if not count or rest or meta.get('fields', count) != count:
            raise ValueError('incomplete raw RGB sequence')
        still = count == 1
        if args.seconds and not still:
            frames = min(count, math.ceil(args.seconds*fps))
            with path.open('rb') as src, dest.open('wb') as out:
                for _ in range(frames):
                    out.write(src.read(stride))
        else:
            dest = path
    else:
        paths = sorted(path.glob('*.exr')) if directory else [path]
        if not paths:
            raise ValueError('expected an EXR sequence, sorted by filename')
        s = probe(paths[0])
        size = s['width'], s['height']
        transfer = s.get('color_transfer')
        linear = directory or ext in ('.exr', '.hdr') or transfer in ('linear','smpte2084','arib-std-b67')
        order, filters = 'progressive', []
        if args.media:
            args.source_info = {k: s.get(k) for k in ('color_space','color_range','color_transfer',
                                                      'field_order','pix_fmt','avg_frame_rate')}
            if linear:
                if args.field_order in ('tff','bff') or s.get('field_order') in ('tt','tb','bb','bt'):
                    raise ValueError('interlaced linear/HDR input is unsupported')
            else:
                order, filters = video_filters(s, args)
            args.source_info['display_order'] = order
        if transfer in ('smpte2084', 'arib-std-b67'):
            filters.append('zscale=transfer=linear:primaries=bt709:npl=100,format=gbrpf32le')
        if directory:
            fps = args.input_fps or 50
            if args.seconds:
                paths = paths[:math.ceil(args.seconds*fps)]
            still = len(paths) == 1
        elif still:
            fps = 25
        elif order != 'progressive':
            fps = 50
        elif args.depth and args.input_fps:
            fps = args.input_fps
            filters.append(f'fps={fps}:start_time=0')
        elif args.input_fps:
            fps = args.input_fps
        elif s.get('avg_frame_rate') in (None, '0/0') or s['avg_frame_rate'] != s.get('r_frame_rate'):
            # For irregular timestamps sample the timeline at PAL field times.
            fps = 50
            filters.append('fps=50')
        else:
            fps = float(Fraction(s['avg_frame_rate']))
        limit = None
        if args.seconds and not (directory or still):
            limit = math.ceil(args.seconds*fps)
        decode(paths, dest, size, linear, filters, limit, args.start)

    camera = args.camera or ('projected' if linear and (directory or raw or ext=='.exr') else 'lens')
    args.source_info.update(camera=camera, input_fps=fps,
                            samples='linear_f32' if linear else 'rgb24_gamma22',
                            width=size[0], height=size[1])
    if camera == 'sensor' and args.f_number is not None:
        raise ValueError('--f-number requires optics')
    if camera == 'projected' and not linear:
        raise ValueError('projected input requires linear light')
    if camera == 'projected' and size[0]*3 != size[1]*4:
        # The renderer supplies the whole projection. Fit inside the sensor,
        # including both ceiling lights in a square cvs_itmo frame.
        w, h = size
        unit = max((w+3)//4, (h+2)//3)
        x, y = (4*unit-w)//2, (3*unit-h)//2
        data = np.memmap(dest, mode='r', dtype='<f4').reshape(-1,h,w,3)
        dest = tmp/'projection.f32'
        padded = np.zeros((3*unit,4*unit,3),dtype='<f4')
        with dest.open('wb') as output:
            for rgb in data:
                padded[y:y+h,x:x+w] = rgb
                padded.tofile(output)
        size = 4*unit, 3*unit

    if still and not args.depth:
        # Hold the image across both fields and give the receiver time to lock.
        data = dest.read_bytes()
        dest = tmp/'still.raw'
        fps = 25
        with dest.open('wb') as f:
            for _ in range(round(args.seconds*25) if args.seconds else 4):
                f.write(data)
    if not 1 <= fps <= 1000:
        raise ValueError('input fps must be between 1 and 1000')
    if args.focus_m is not None and camera != 'lens':
        raise ValueError('only the planar lens accepts --focus-m')
    if camera == 'off':
        if any(v is not None for v in (args.gain, args.shutter_ms, args.f_number, args.ccd_smear)):
            raise ValueError('camera controls require an active camera')
        if linear:
            # Deliberate display conversion ONLY for the direct-to-PAL control.
            data = np.memmap(dest, mode='r', dtype='<f4').reshape(-1, size[1], size[0], 3)
            dest = tmp/'display.rgb'
            with dest.open('wb') as f:
                for rgb in data:
                    if not np.isfinite(rgb).all() or rgb.min() < 0:
                        raise ValueError('invalid scene light')
                    np.rint(np.minimum(rgb, 1)**(1/2.2)*255).astype(np.uint8).tofile(f)
        # Only convert time here. C samples the full-size frame just like a PNG.
        if fps == 50:
            return ['video', '--input', dest, '--input-size', *map(str, size), '--input-fps', '50']
        if fps != 25:
            direct = tmp/'direct.rgb'
            subprocess.run([*FFMPEG, '-f', 'rawvideo', '-pixel_format', 'rgb24',
                            '-video_size', f'{size[0]}x{size[1]}', '-framerate', str(fps), '-i', dest,
                            '-vf', 'fps=25', '-pix_fmt', 'rgb24', '-f', 'rawvideo', direct], check=True)
            dest = direct
        return ['video', '--input', dest, '--input-size', *map(str, size)]
    optics = '--sensor-only' if camera == 'sensor' else '--lens'
    flags = ['video', '--input', dest, optics, '--input-size', *map(str, size), '--input-fps', str(fps)]
    if args.keep and not args.monitor:
        flags.append('--camera-log')
    if args.depth:
        depth = args.depth
        stride = size[0]*size[1]*2
        frames = dest.stat().st_size // (size[0]*size[1]*(12 if linear else 3))
        planes, rest = divmod(depth.stat().st_size, stride)
        if rest or planes < frames or (planes > frames and not args.seconds):
            raise ValueError('expected one uint16 depth plane per input frame')
        if planes > frames:
            depth = tmp/'depth.d16'
            with args.depth.open('rb') as src, depth.open('wb') as out:
                for _ in range(frames):
                    out.write(src.read(stride))
        flags += ['--depth', depth, '--depth-near-m', str(args.depth_near_m),
                  '--depth-far-m', str(args.depth_far_m)]
        if args.focus_track:
            flags += ['--focus-track', args.focus_track]
    if linear:
        flags.append('--linear-rgb')
    if camera == 'projected':
        flags.append('--projected')
    for key in ('focus_m', 'f_number', 'shutter_ms', 'gain', 'ccd_smear',
                'camera_seed', 'device_seed', *DEGRADED, *DETAIL):
        value = getattr(args, key)
        if value is None and key == 'ccd_smear':
            value = .002 if linear else .09
        if value is None and key == 'gain' and camera == 'projected':
            value = 1
        if value is not None:
            flags.extend(['--'+key.replace('_','-'), str(value)])
    return flags


CRT_BYTES = 768*576*3
VIEWS = ['crt', 'gray', 'bayer', 'floyd', 'ascii']


def export(folder, output, screen, audio=None, insert=None, credit=None):
    crt = screen == 'crt'
    video = ['-f', 'rawvideo', '-pixel_format', 'rgb24', '-video_size', '768x576', '-framerate', '50']
    if output.suffix.lower() == '.png':
        if crt:
            if not (folder/'crt.png').exists():
                with (folder/'crt.rgb').open('rb') as f:
                    f.seek(-CRT_BYTES, 2)
                    subprocess.run([*FFMPEG, *video, '-i', '-', '-frames:v', '1', folder/'crt.png'],
                                   input=f.read(), check=True)
            shutil.copyfile(folder/'crt.png', output)
        else:
            subprocess.run([*FFMPEG, '-i', folder/'decoded.png', '-vf', 'scale=768:576:flags=area,setsar=1',
                            '-frames:v', '1', output], check=True)
        return
    filters = []
    if crt:
        source = [*video, '-i', folder/'crt.rgb']
    else:
        with (folder/'lines.csv').open() as f:
            n = sum(1 for _ in f)-1
        frames, extra = divmod(n, 576)
        if extra or not frames:
            raise ValueError('direct preview requires complete PAL frames')
        source = ['-framerate', f'25/{frames}', '-i', folder/'fields.png']
        filters = ['-vf', f'untile=1x{2*frames},weave=first_field=top,scale=768:576:flags=area,setsar=1']
    if insert:
        captured, first, last = insert
        source += ['-f', 'rawvideo', '-pixel_format', 'rgb24', '-video_size', '160x120',
                   '-framerate', '50', '-i', captured]
        filters = ['-filter_complex', '[1:v]scale=768:576:flags=neighbor[p];'
                   f"[0:v][p]overlay=enable='gte(t,{first/50})*lt(t,{last/50})'"]
    if audio:
        source += [*sound.PCM, '-i', audio]
        # The opposite-channel echoes and tape noise can produce large peaks
        # with joint stereo. Keep separate channels through the AAC encoder.
        filters += ['-c:a', 'aac', '-b:a', '384k', '-aac_coder', 'fast',
                    '-aac_ms', '0', '-aac_is', '0', '-aac_pns', '0']
    else:
        filters += ['-an']
    if credit:
        filters += ['-metadata', 'comment='+credit]
    subprocess.run([*FFMPEG, *source, *filters, '-c:v', 'libx264', '-preset', 'fast',
                    '-crf', '16', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', output], check=True)


def present(a, tmp, folder, monitor=False):
    insert = None
    if a.keep and (a.showcase or monitor):
        options = {k: getattr(a, k) for k in ('delay_fields', 'decay_ms', 'exposure_ms', 'sound',
                                             'audio_echo', 'seed', 'showcase')}
        (folder/'monitor.json').write_text(json.dumps(options, indent=2)+'\n')
    if a.showcase:
        frames = round(a.seconds*25)
        paths = reel.capture(a.exe.resolve(), a.input, a.start, frames, a.seed, a.jobs, folder/'recordings')
        controls = reel.program(frames)
    elif monitor:
        paths = [folder/'take.raster']
        controls = [(a.input_light, a.feedback, a.zoom, a.rotation, a.feedback_black, VIEWS.index(a.view))]
    if a.showcase or monitor:
        reel.monitor(a.exe.resolve(), paths, folder/'crt.rgb', folder/'light.csv', controls,
                     a.exposure_ms, a.decay_ms, a.delay_fields)
    if a.showcase:
        insert = reel.scan_insert(a.exe.resolve(), folder/'crt.rgb', frames, folder)
    audio = None
    if a.output.suffix.lower() == '.mp4' and a.media and a.sound != 'mute':
        if a.screen == 'crt':
            fields = (folder/'crt.rgb').stat().st_size//CRT_BYTES
        else:
            with (folder/'lines.csv').open() as f:
                fields = (sum(1 for _ in f)-1)//288
        audio = sound.mix(a.exe.resolve(), a.input, a.start, fields, a.seed,
                          a.sound, a.showcase, a.audio_echo, tmp)
    encoded = tmp/('result'+a.output.suffix.lower())
    export(folder, encoded, a.screen, audio, insert, a.credit)
    encoded.replace(a.output)


def mixer_flags(a, tmp):
    path = a.mix_b.resolve()
    flags = ['--b-ppm', str(a.b_ppm), '--b-offset-ms', str(a.b_offset_ms)]
    for time, gain in a.mix_point or ():
        flags += ['--mix-point', str(time), str(gain)]
    if path.suffix.lower() == '.f32':
        return ['--mix-b',path,*flags]
    if path.suffix.lower() != '.rgb':
        # Independent 25p input to a second PAL encoder. No image blending.
        dest = tmp/'b.rgb'
        cmd = [*FFMPEG,'-ss',str(a.b_start),'-i',path,'-an']
        if a.seconds:
            duration = a.seconds*(1+a.b_ppm*1e-6)/(1+(a.adc_ppm or 0)*1e-6)+max(0,a.b_offset_ms)/1000
            cmd += ['-frames:v',str(math.ceil(25*duration))]
        subprocess.run([*cmd,'-vf','fps=25,scale=768:576:force_original_aspect_ratio=increase,crop=768:576',
                        '-pix_fmt','rgb24','-f','rawvideo',dest],check=True)
        path = dest
    return ['--mix-rgb',path,*flags]


def main():
    p = ArgumentParser(description=__doc__)
    p.add_argument('input', type=Path, help='image, video, EXR folder, linear .f32, RGB24 .rgb or VHS .dgv')
    p.add_argument('output', type=Path, help='MP4 or final PNG')
    p.add_argument('--exe', type=Path, default=ROOT/'build'/('degraded.exe' if sys.platform=='win32' else 'degraded'))
    p.add_argument('--keep', type=Path, help='save diagnostics and signals to a new folder')
    p.add_argument('--seconds', type=float, help='limit the clip or hold a still')
    p.add_argument('--start', type=float, default=0, help='video start time in seconds')
    p.add_argument('--linear-rgb', action='store_true', help='interpret .rgb as linear float32 LE')
    p.add_argument('--input-fps', type=float)
    p.add_argument('--input-size', type=int, nargs=2)
    p.add_argument('--camera', choices=['lens','projected','sensor','off'])
    p.add_argument('--field-order', choices=['auto','progressive','tff','bff'], default='auto',
                   help='video display order (auto uses decoded field flags)')
    p.add_argument('--depth', type=Path, help='uint16le inverse depth per frame, white is near')
    p.add_argument('--depth-near-m', type=float, help='virtual distance for white (default 0.1)')
    p.add_argument('--depth-far-m', type=float, help='virtual distance for black (default 12)')
    p.add_argument('--focus-track', type=Path, help='focus in metres per input frame, requires --depth')
    p.add_argument('--degrade', action='store_true', help='sensor noise, drift, lag and a fresh take')
    p.add_argument('--randomize', action='store_true', help='sample a camera and tape for the whole take')
    p.add_argument('--source-height', type=int, help='sample 1..576 rows before optics (default 256), 0 = native')
    p.add_argument('--sensor-noise', type=float, help='shot, readout and fixed pattern strength (0..3)')
    p.add_argument('--detail-h', type=float, help='horizontal luma detail gain (0..1, default 0)')
    p.add_argument('--detail-v', type=float, help='vertical luma detail gain within each field (0..1, default 0)')
    p.add_argument('--detail-radius', type=int, choices=range(1,13), metavar='N',
                   help='horizontal radius in 24 MHz samples (1..12, default 5)')
    p.add_argument('--drift', type=float, help='slow gain and white-balance drift (0..3)')
    p.add_argument('--lag', type=float, help='charge retained between fields (0..0.95)')
    for key in ('gain', 'f-number', 'shutter-ms', 'focus-m', 'ccd-smear', 'decay-ms', 'exposure-ms'):
        p.add_argument('--'+key, type=float)
    p.add_argument('--vhs', choices=['off','sp','worn','tracking'])
    p.add_argument('--vhs-save', type=Path, help='also save the magnetic tracks to a new .dgv file')
    p.add_argument('--vhs-erase', dest='edits', action=TapeEdit, nargs=3,
                   metavar=('START_MS', 'LENGTH_MS', 'PEAK'), help='erase a .dgv region, peak 3 for full erase')
    p.add_argument('--vhs-write', dest='edits', action=TapeEdit, nargs=5,
                   metavar=('CLIP.dgv', 'FROM_MS', 'START_MS', 'LENGTH_MS', 'PEAK'),
                   help='overwrite a .dgv region, offsets must differ by whole 40 ms frames')
    p.add_argument('--seed', type=seed_value, help='take and playback seed, uint32 or random')
    p.add_argument('--camera-seed', type=seed_value, help='independent camera take, uint32 or random')
    p.add_argument('--device-seed', type=seed_value, help='fixed sensor pattern, uint32 or random')
    p.add_argument('--tape-seed', type=seed_value, help='physical tape defects, uint32 or random')
    p.add_argument('--dropouts', type=float, help='override VHS damage, 0..10 defect starts per field')
    p.add_argument('--vhs-scar', type=float, nargs=3, metavar=('X_MM','Y_MM','RADIUS_MM'))
    p.add_argument('--tracking-um', type=float, help='offset across an SP track in micrometres')
    p.add_argument('--instability', type=float, help='VHS transport and sync faults, 0..2, 0 for reference')
    p.add_argument('--event-rate', type=float, help='incident attempts per second, 0..12, 0 for steady wear')
    p.add_argument('--compensate', action='store_true')
    p.add_argument('--chroma-2h', action='store_true', help='use the VHS playback colour comb filter')
    p.add_argument('--pll', action='store_true', help='independent line, field and colour PLLs')
    p.add_argument('--mix-b', type=Path, help='second video, PAL CVBS .f32 or 768x576 RGB24 .rgb at 25 fps')
    p.add_argument('--b-start', type=float, help='start in second video (seconds)')
    p.add_argument('--b-ppm', type=float, help='B clock offset (default +90 ppm)')
    p.add_argument('--b-offset-ms', type=float, help='B phase advance in ms, negative delays it')
    p.add_argument('--mix-point', type=float, action='append', nargs=2, metavar=('MS','B_GAIN'),
                   help='linear voltage crossfade, ordered points, 0=A and 1=B')
    p.add_argument('--typed-channel', action='store_true', help='compile echo, noise and receiver branches')
    p.add_argument('--physical', action='store_true', help='enable line driver, AC coupling, clamp and sync AGC')
    p.add_argument('--rise-ns', type=float, help='10-90 percent driver rise time (20..500 ns)')
    p.add_argument('--termination-ohm', type=float, help='CVBS line termination (10..10000 ohms)')
    p.add_argument('--resampler', choices=('cubic','sinc'), help='TX to ADC interpolation (default cubic)')
    p.add_argument('--tx-ppm', type=float, help='transmitter clock offset in ppm, enables PLL')
    p.add_argument('--adc-ppm', type=float, help='receiver sample clock offset in ppm, enables PLL')
    p.add_argument('--fsc-ppm', type=float, help='TX carrier offset in ppm (default follows TX clock)')
    p.add_argument('--rx-ppm', type=float, help='free-running horizontal oscillator offset in ppm, enables PLL')
    p.add_argument('--v-ppm', type=float, help='free-running field oscillator offset in ppm')
    p.add_argument('--colour-ppm', type=float, help='free-running colour oscillator offset in ppm')
    for ref in ('h', 'v', 'burst'):
        p.add_argument('--omit-'+ref, nargs=2, type=float, metavar=('START_MS','LENGTH_MS'),
                       help='blank transmitter reference for one interval')
    p.add_argument('--cvbs', action='append', nargs=3, metavar=('STAGE','A','B'),
                   help='repeat in signal order before the receiver: sine Hz peak_V, noise peak_V seed, '
                        'cut/unsync/window start_ms length_ms, feedback delay_us gain')
    p.add_argument('--screen', choices=['crt','direct'], default='crt')
    p.add_argument('--showcase', action='store_true', help='sequence of camera, VHS, feedback and sound cues')
    p.add_argument('--jobs', type=int, help='simultaneous two-second recordings in --showcase (default 2)')
    p.add_argument('--feedback', type=float, help='return sensor gain, 0..5')
    p.add_argument('--input-light', type=float, help='source contribution, 0..2')
    p.add_argument('--feedback-black', type=float, help='return black level in linear light, 0..1')
    p.add_argument('--zoom', type=float, help='magnification per return, .25..4')
    p.add_argument('--rotation', type=float, help='clockwise degrees per return')
    p.add_argument('--delay-fields', type=int, choices=range(1,26), metavar='N', help='1..25 PAL fields')
    p.add_argument('--view', choices=VIEWS, help='presentation after the feedback loop')
    p.add_argument('--sound', choices=['source','cassette','mute'], help='default source, cassette for showcase')
    p.add_argument('--audio-echo', type=float, help='six alternating stereo returns at 200 ms, 0..1')
    p.add_argument('--credit', help='MP4 source credit and license')
    a = p.parse_args()
    if a.mix_b:
        if not a.mix_b.is_file() or a.mix_b.resolve()==a.output.resolve():
            p.error('--mix-b requires a separate input file')
        a.pll = True
        a.b_start = a.b_start or 0
        a.b_ppm = 90 if a.b_ppm is None else a.b_ppm
        a.b_offset_ms = a.b_offset_ms or 0
        if not (0 <= a.b_start < math.inf and -2000 <= a.b_ppm <= 2000 and math.isfinite(a.b_offset_ms)):
            p.error('expected nonnegative B start, finite offset and B clock within +/-2000 ppm')
        if a.b_start and a.mix_b.suffix.lower() in ('.rgb','.f32'):
            p.error('--b-start is for encoded video. Use --b-offset-ms for raw input')
        previous = -1
        for time,gain in a.mix_point or ():
            if not (0 <= time < math.inf and time > previous and 0 <= gain <= 1):
                p.error('mix points need increasing nonnegative times and B gain in 0..1')
            previous = time
    elif any(x is not None for x in (a.b_start,a.b_ppm,a.b_offset_ms,a.mix_point)):
        p.error('B controls require --mix-b')
    clocks = ('tx_ppm', 'adc_ppm', 'fsc_ppm', 'rx_ppm', 'v_ppm', 'colour_ppm')
    intervals = ('omit_h', 'omit_v', 'omit_burst')
    if a.physical:
        if a.mix_b:
            p.error('--physical requires a single source')
        a.pll = True
        a.rise_ns = 200 if a.rise_ns is None else a.rise_ns
        a.termination_ohm = 75 if a.termination_ohm is None else a.termination_ohm
        if not 20 <= a.rise_ns <= 500 or not 10 <= a.termination_ohm <= 10000:
            p.error('expected 20..500 ns and 10..10000 ohms')
    elif a.rise_ns is not None or a.termination_ohm is not None:
        p.error('line controls require --physical')
    if a.resampler:
        if a.resampler == 'sinc' and a.mix_b:
            p.error('--resampler sinc requires a single source')
        a.pll = True
    for name in clocks:
        ppm = getattr(a, name)
        limit = 20000 if name == 'v_ppm' else 2000
        if ppm is not None:
            if not -limit <= ppm <= limit:
                p.error(f'--{name.replace("_","-")} must be between {-limit} and {limit} ppm')
            a.pll = True
    for name in intervals:
        interval = getattr(a, name)
        if interval:
            if not (0 <= interval[0] < math.inf and 0 < interval[1] < math.inf):
                p.error('reference omissions require non-negative start and positive duration')
            a.pll = True
    a.media = a.input.is_file() and a.input.suffix.lower() not in STILLS | {'.f32','.rgb','.dgv'}
    manual = any(k is not None for k in (a.feedback, a.zoom, a.rotation, a.input_light, a.feedback_black, a.view))
    monitor = manual or a.delay_fields is not None
    if a.field_order != 'auto' and (not a.media or a.showcase):
        p.error('--field-order needs a regular video input')
    if a.physical and monitor:
        p.error('--physical requires a regular receiver output')
    if a.typed_channel and a.showcase:
        p.error('--typed-channel requires a regular take')
    a.monitor = monitor
    if a.showcase:
        if not a.media or not a.seconds or a.output.suffix.lower() != '.mp4':
            p.error('--showcase requires a video, --seconds and MP4 output')
        if manual or a.pll or a.cvbs or a.degrade or a.randomize or a.linear_rgb or a.chroma_2h or a.compensate or any(
                getattr(a,k) is not None for k in (*DEGRADED, *DETAIL, 'camera_seed', 'tape_seed', 'device_seed',
                'input_size','input_fps','camera','focus_m','f_number','shutter_ms','gain','ccd_smear',
                'vhs','edits','vhs_save','vhs_scar','instability','event_rate','dropouts','tracking_um')):
            p.error('--showcase controls camera, tape, mixer and views')
        if a.jobs is None:
            a.jobs = 2
        if a.jobs < 1:
            p.error('--jobs must be positive')
    elif a.jobs is not None:
        p.error('--jobs requires --showcase')
    if a.audio_echo is not None and (not 0 <= a.audio_echo <= 1 or a.sound == 'mute'):
        p.error('--audio-echo needs sound and a level in 0..1')
    if (a.sound in ('cassette','source') or a.audio_echo is not None) and (
            a.output.suffix.lower() != '.mp4' or not a.media):
        p.error('sound requires video input and MP4 output')
    a.sound = a.sound or ('cassette' if a.showcase else 'source')
    a.vhs = a.vhs or 'sp'
    if monitor or a.showcase:
        if a.screen != 'crt':
            p.error('feedback and display modes require --screen crt')
        a.delay_fields = a.delay_fields or 2
        a.view = a.view or 'crt'
        for name, lo, hi, default in [('feedback',0,5,0), ('zoom',.25,4,1), ('rotation',-360,360,0),
                                      ('input_light',0,2,1), ('feedback_black',0,1,0),
                                      ('exposure_ms',.001,40,40), ('decay_ms',.001,1000,4 if a.showcase else 1)]:
            if getattr(a,name) is None:
                setattr(a,name,default)
            elif not lo <= getattr(a,name) <= hi:
                p.error(f"--{name.replace('_','-')} must be between {lo} and {hi}")
    from_tape = a.input.suffix.lower() == '.dgv'
    if a.depth:
        if from_tape or a.showcase or a.camera not in (None, 'lens') or a.source_height:
            p.error('--depth requires a native-resolution lens input')
        if a.start:
            p.error('trim RGB, depth and focus together before rendering with --depth')
        if a.focus_track and a.focus_m is not None:
            p.error('choose either --focus-track or --focus-m')
        for path in (a.depth, a.focus_track):
            if path and (not path.is_file() or path.resolve() == a.output.resolve()):
                p.error(f'expected a separate camera input file: {path}')
        a.camera, a.source_height = 'lens', 0
        if a.depth_near_m is None:
            a.depth_near_m = .1
        if a.depth_far_m is None:
            a.depth_far_m = 12
        if not .1 <= a.depth_near_m < a.depth_far_m <= 10000:
            p.error('depth distances require 0.1 <= near < far <= 10000')
    elif a.focus_track or a.depth_near_m is not None or a.depth_far_m is not None:
        p.error('depth distances and --focus-track require --depth')
    if a.vhs_save and (a.vhs_save.suffix.lower() != '.dgv' or a.vhs_save.exists()):
        p.error('--vhs-save needs a new .dgv file')
    if a.edits and not from_tape:
        p.error('VHS edits require a .dgv input')
    if from_tape:
        if a.vhs_save and not a.edits:
            p.error('use --vhs-erase or --vhs-write to create a new version of a .dgv input')
        if any(x is not None for x in (a.tape_seed, a.vhs_scar, a.dropouts)):
            p.error('the .dgv input already contains the recording and tape damage')
        if a.linear_rgb or a.start or a.randomize or a.degrade or any(getattr(a, k) is not None for k in
                (*DEGRADED, *DETAIL, 'camera_seed', 'device_seed', 'camera', 'input_size', 'input_fps', 'seconds',
                 'focus_m', 'f_number', 'shutter_ms', 'gain', 'ccd_smear')):
            p.error('a .dgv input plays the full recording without source or camera settings')
    select_take(a)
    if a.camera == 'off' and any(getattr(a, k) is not None for k in (*DEGRADED, *DETAIL, 'camera_seed', 'device_seed')):
        p.error('custom source height and sensor controls require an active camera')
    if a.source_height is None:
        a.source_height = DEGRADED['source_height']
    for key, bound in [('source_height',576), ('sensor_noise',3), ('drift',3), ('lag',.95),
                       ('detail_h',1), ('detail_v',1), ('dropouts',10), ('instability',2), ('event_rate',12)]:
        if getattr(a, key) is not None and not 0 <= getattr(a, key) <= bound:
            p.error(f"--{key.replace('_','-')} must be between 0 and {bound}")
    if not 0 <= a.start < math.inf:
        p.error('--start must be finite and nonnegative')
    if a.seconds is not None:
        if not .04 <= a.seconds <= (2**32-1)/25:
            p.error('--seconds must specify at least one complete PAL frame')
        a.seconds = math.floor(a.seconds*25+1e-9)/25
    if a.input_fps is not None and not 1 <= a.input_fps <= 1000:
        p.error('--input-fps must be between 1 and 1000')
    if a.screen == 'direct' and (a.decay_ms is not None or a.exposure_ms is not None):
        p.error('screen controls require --screen crt')
    if a.fsc_ppm is not None and a.vhs != 'off':
        p.error('--fsc-ppm requires --vhs off')
    if a.vhs == 'off' and (from_tape or a.vhs_save or a.compensate or a.chroma_2h or any(x is not None for x in
                           (a.tape_seed, a.dropouts, a.instability, a.event_rate, a.vhs_scar, a.tracking_um))):
        p.error('tape controls require VHS')
    if a.tracking_um is not None and not -49 <= a.tracking_um <= 49:
        p.error('--tracking-um must be between -49 and 49')
    if a.vhs_scar:
        x, y, radius = a.vhs_scar
        if not (0 <= x < math.inf and 0 <= y <= 12.65 and 0 < radius <= 12.65):
            p.error('--vhs-scar expects x >= 0, y in 0..12.65 and radius in (0,12.65] mm')
    if a.event_rate and not a.instability:
        p.error('events require positive --instability')
    if a.output.suffix.lower() not in ('.mp4', '.png') or a.output.resolve() == a.input.resolve():
        p.error('choose a separate .mp4 or .png output')
    if a.keep and a.keep.exists():
        p.error('--keep requires a new folder')
    if not a.exe.is_file():
        p.error('build Degraded or specify --exe')
    seeds = {key: getattr(a,key) for key in ('seed','camera_seed','device_seed','tape_seed')
             if getattr(a,key) is not None}
    selected = dict(seeds)
    if a.randomize:
        selected.update({k:getattr(a,k) for k in (*DEGRADED,'dropouts') if getattr(a,k) is not None})
    if a.instability:
        selected.update(instability=a.instability, event_rate=a.event_rate)
    print(' '.join(f"--{key.replace('_','-')} {value}" for key,value in selected.items()),
          file=sys.stderr, flush=True)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.output.parent) as work:
        tmp = Path(work)
        folder = a.keep or tmp/'signals'
        if a.showcase:
            folder.mkdir(parents=True)
            present(a, tmp, folder)
            print(a.output)
            return
        flags = ['tape', '--input', a.input] if from_tape else prepare(a, tmp)
        if a.mix_b:
            flags += mixer_flags(a,tmp)
        for edit in a.edits or ():
            flags.extend(edit)
        if a.seconds:
            flags += ['--frames', str(round(a.seconds*25))]
        folder.mkdir(parents=True)
        if a.vhs != 'off':
            flags += ['--vhs', a.vhs]
            if a.vhs_save:
                a.vhs_save.parent.mkdir(parents=True, exist_ok=True)
                flags += ['--vhs-save', a.vhs_save]
            if a.instability:
                flags += ['--instability', str(a.instability), '--event-rate', str(a.event_rate)]
            if a.tape_seed is not None:
                flags += ['--tape-seed', str(a.tape_seed)]
            if a.dropouts is not None:
                flags += ['--dropouts', str(a.dropouts)]
            if a.vhs_scar:
                flags += ['--vhs-scar', *map(str, a.vhs_scar)]
            if a.tracking_um is not None:
                flags += ['--tracking-um', str(a.tracking_um)]
            if a.compensate:
                flags.append('--compensate')
            if a.chroma_2h:
                flags.append('--chroma-2h')
        if a.typed_channel:
            flags.append('--typed-channel')
        if a.physical:
            flags += ['--physical', '--rise-ns', str(a.rise_ns), '--termination-ohm', str(a.termination_ohm)]
        if a.pll:
            flags.append('--pll')
            if a.resampler:
                flags += ['--resampler', a.resampler]
            for name in clocks:
                if getattr(a,name) is not None:
                    flags += ['--'+name.replace('_','-'), str(getattr(a,name))]
            for name in intervals:
                if getattr(a,name):
                    flags += ['--'+name.replace('_','-'), *map(str,getattr(a,name))]
        for stage in a.cvbs or ():
            flags.extend(['--cvbs', *stage])
        if monitor:
            flags += ['--raster-out', folder/'take.raster']
        elif a.screen == 'crt':
            flags.append('--crt-video' if a.output.suffix.lower()=='.mp4' else '--display')
            if a.decay_ms is not None:
                flags += ['--decay-ms', str(a.decay_ms)]
            if a.exposure_ms is not None:
                flags += ['--exposure-ms', str(a.exposure_ms)]
        if a.keep:
            settings = dict(seeds, vhs=a.vhs, instability=a.instability, event_rate=a.event_rate)
            if a.mix_b:
                settings.update(mix_b=str(a.mix_b), b_start=a.b_start, b_ppm=a.b_ppm,
                                b_offset_ms=a.b_offset_ms, mix_point=a.mix_point)
            if a.cvbs:
                settings['cvbs'] = a.cvbs
            if a.typed_channel:
                settings['typed_channel'] = True
            if a.physical:
                settings.update(physical=True, rise_ns=a.rise_ns, termination_ohm=a.termination_ohm)
            if a.pll:
                settings.update(pll=True, resampler=a.resampler or "cubic", **{k: getattr(a,k) or 0 for k in clocks})
                if a.fsc_ppm is None:
                    settings['fsc_ppm'] = settings['tx_ppm']
                settings.update({k: getattr(a,k) for k in intervals if getattr(a,k)})
            if from_tape:
                settings['vhs_input'] = str(a.input)
                if a.edits:
                    settings['vhs_edits'] = a.edits
            else:
                settings.update({k: getattr(a,k) or 0 for k in DEGRADED}, dropouts=a.dropouts,
                                source=a.source_info)
            if not from_tape and a.camera != 'off':
                if a.depth:
                    settings.update(depth=str(a.depth), depth_near_m=a.depth_near_m,
                                    depth_far_m=a.depth_far_m, f_number=a.f_number or 2,
                                    focus_track=str(a.focus_track) if a.focus_track else None,
                                    focus_m=None if a.focus_track else (a.focus_m or 3))
                settings.update(detail_h=a.detail_h or 0, detail_v=a.detail_v or 0,
                                detail_radius=a.detail_radius or 5)
                settings.setdefault('camera_seed', a.seed)
                settings.setdefault('device_seed', 1)
            if a.vhs != 'off':
                if not from_tape:
                    settings.setdefault('tape_seed', 1)
                    settings.update(vhs_scar=a.vhs_scar)
                if a.vhs_save:
                    settings['vhs_save'] = str(a.vhs_save)
                settings.update(tracking_um=a.tracking_um, compensate=a.compensate, chroma_2h=a.chroma_2h)
            (folder/'take.json').write_text(json.dumps(settings, indent=2)+'\n')
        subprocess.run([a.exe.resolve(), '--out', folder, '--seed', str(a.seed),
                        '--pal03', *flags], check=True, stdout=subprocess.DEVNULL)
        present(a, tmp, folder, monitor)
    print(a.output)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
