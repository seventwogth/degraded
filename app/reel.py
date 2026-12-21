"""Render a succession of short PAL recordings into one continuous monitor session."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile

FPS = 25
SHOT = 2 * FPS


def recorder(index, total, seed):
    # Settings belong to a recording, never to the worker which happens to run it.
    t = 72 * index / total
    ident = (seed + index * 2654435761) & 0xffffffff
    flags = ['--seed', ident, '--camera-seed', ident, '--device-seed', seed, '--tape-seed', ident ^ 0x90424,
             '--source-height', 256, '--ccd-smear', .085, '--lens', '--input-fps', 25]
    if t >= 4:
        flags += ['--sensor-noise', 1.15, '--lag', .18, '--drift', 1.1]
    if 26 <= t < 30 or 58 <= t < 62:
        flags += ['--vhs', 'tracking', '--dropouts', 4, '--instability', 1.7, '--event-rate', 6]
    elif 6 <= t < 40 or 52 <= t < 68:
        flags += ['--vhs', 'worn', '--dropouts', 2.2, '--instability', 1.15, '--event-rate', 2.6,
                  '--tracking-um', 9, '--chroma-2h', '--vhs-scar', 48.02, 5.05, .11]
        if 30 <= t < 40:
            flags += ['--compensate']
    else:
        flags += ['--vhs', 'sp']
    if 12 <= t < 68:
        flags += ['--loaded', '--echo', .062, '--channel-c-pf', 220, '--noise', .003]
    return list(map(str, flags))


def capture(exe, source, start, frames, seed, jobs, folder):
    """Conform once to a common time base, without an intermediate spatial resize."""
    folder.mkdir(parents=True, exist_ok=False)
    streams = json.loads(subprocess.check_output(['ffprobe', '-v', 'error', '-select_streams', 'v:0',
        '-show_entries', 'stream=width,height:stream_side_data=rotation', '-of', 'json', source]))['streams']
    if not streams:
        raise ValueError(f'no video in {source}')
    size = streams[0]
    width, height = size['width'], size['height']
    if any(int(item.get('rotation', 0)) % 180 for item in size.get('side_data_list', [])):
        width, height = height, width
    stride = width * height * 3
    shots = list(range(0, frames, SHOT))
    flags = [recorder(i, len(shots), seed) for i in range(len(shots))]
    config = dict(width=width, height=height, frames=frames, start=start, source=str(source),
                  seed=seed, shot_frames=SHOT, settings=flags)
    paths = [folder/f'{i:04}.raster' for i in range(len(shots))]

    def record(i, raw):
        subprocess.run([exe, '--pal03', 'video', '--input', raw, '--input-size', str(width), str(height),
                        *flags[i], '--raster-out', paths[i]], check=True, stdout=subprocess.DEVNULL)
        raw.unlink()
        print(f'PAL {i+1}/{len(shots)}', flush=True)

    command = ['ffmpeg', '-v', 'error', '-nostdin', '-ss', str(start), '-i', source,
               '-map', '0:v:0', '-vf', 'fps=25', '-frames:v', str(frames),
               '-pix_fmt', 'rgb24', '-f', 'rawvideo', 'pipe:1']
    with tempfile.TemporaryDirectory(dir=folder) as scratch, ThreadPoolExecutor(jobs) as pool:
        active = []
        with subprocess.Popen(command, stdout=subprocess.PIPE) as decoder:
            for i, first in enumerate(shots):
                if len(active) == jobs:
                    active.pop(0).result()
                raw = Path(scratch)/f'{i}.rgb'
                with raw.open('wb') as output:
                    for _ in range(min(SHOT, frames-first)):
                        data = decoder.stdout.read(stride)
                        if len(data) != stride:
                            raise ValueError('source shorter than requested showcase')
                        output.write(data)
                active.append(pool.submit(record, i, raw))
            if decoder.wait():
                raise ValueError('video decode failed')
        for task in active:
            task.result()
    (folder/'recording.json').write_text(json.dumps(config, indent=2)+'\n')
    return paths


# Time in a 72-second performance, source light, gain, scale, clockwise degrees, black.
CUES = [
    (0, 1, 0, 1, 0, 0), (6, 1, 0, 1, 0, 0),
    (12, .86, .45, .98, 1, .005), (16, .60, .78, .925, 5, .012),
    (20, .45, .91, .87, 10, .02), (25, .42, .97, .84, 14, .015),
    (26, 1, .32, .94, 0, .01), (30, 1, .38, 1, 0, .01),
    (34, .52, .88, 1.08, -6, .015), (38, .42, .94, 1.13, -9, .015),
    (40, 1, 0, 1, 0, 0), (52, 1, 0, 1, 0, 0),
    (54, .58, .82, .90, -12, .025), (58, .4, .96, .8, -22, .015),
    (60, 1, .49, .96, -4, .01), (62, .62, .93, .93, 5, .025),
    (65, .28, 1.08, .87, 12, .045), (65.8, .36, 1.20, .92, 15, .03),
    (66.4, .27, 1.48, .98, 16, .018), (66.8, 0, 1.48, .98, 16, .018),
    (67.4, 0, 1.48, .98, 16, .018), (67.6, 0, .87, .86, 16, .01),
    (68, 0, .85, .86, 16, .01), (68.6, 1, 0, 1, 0, 0), (72, 1, 0, 1, 0, 0)
]


def program(frames):
    k = 0
    for field in range(2*frames):
        t = 72*field/(2*frames)
        while t >= CUES[k+1][0]:
            k += 1
        a, b = CUES[k:k+2]
        u = (t-a[0])/(b[0]-a[0])
        mode = 1 + int((t-40)//3) if 40 <= t < 52 else 0
        yield (*[x + (y-x)*u for x, y in zip(a[1:], b[1:])], mode)


def monitor(exe, paths, rgb, trace, controls, exposure, decay, delay):
    script = ''.join(' '.join(map(str, row))+'\n' for row in controls)
    subprocess.run([exe.with_name('degraded_monitor'), rgb, trace, str(exposure), str(decay),
                    str(delay), *paths], input=script.encode('ascii'), check=True)


def scan_insert(exe, rgb, frames, folder):
    """Route an earlier CRT exposure through a separate, real-time slow scan."""
    if frames < 42*FPS:
        return None
    # Allow 21.40 seconds between the flash and the switch to the recovered image.
    first = round(38.4*frames/36)
    last = round(40*frames/36)
    field = first-1070
    scan = exe.with_name('degraded_scan')
    tape = exe.with_name('degraded_tape')
    frame, tx, rx, result = [folder/name for name in ('still.rgb', 'tx.f32', 'rx.f32', 'received.rgb')]
    with rgb.open('rb') as stream:
        stream.seek(field*768*576*3)
        pixels = stream.read(768*576*3)
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'rawvideo', '-video_size', '768x576',
                    '-pixel_format', 'rgb24', '-i', '-', '-vf', 'scale=160:120:flags=area',
                    '-f', 'rawvideo', frame], input=pixels, check=True)
    subprocess.run([scan, 'gray', 'encode', frame, tx], check=True)
    subprocess.run([tape, tx, '48000', '--write', '.9', '2', '8',
                    '--at', '561', '--erase-mm', '11', '3', '16', '--drop', '284', '9', '.99',
                    '--tape-noise', '42', '.001', '--play', rx, '47.625', '.5', '.8', '.12', '7.58',
                    '--amp-noise', '22', '.002'], check=True)
    with (folder/'scan.csv').open('x') as trace:
        subprocess.run([scan, 'gray', 'decode', rx, result], stdout=trace, check=True)
    return result, first, last
