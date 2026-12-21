"""Stereo soundtrack with a common transport clock and two separate magnetic tracks."""
import subprocess

import numpy as np


RATE = 48000
SPEED = 47.625
PCM = ['-f', 'f32le', '-ar', str(RATE), '-ac', '2']


def read(source, start, samples, tmp):
    stream = subprocess.check_output(['ffprobe', '-v', 'error', '-select_streams', 'a:0',
                                     '-show_entries', 'stream=index', '-of', 'csv=p=0', source])
    if not stream.strip():
        return None
    dest = tmp/'audio.f32'
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-ss', str(start), '-i', source,
                    '-t', str(samples/RATE), '-map', '0:a:0', '-vn',
                    '-af', 'aresample=48000:async=1:first_pts=0,apad', *PCM, dest], check=True)
    with dest.open('r+b') as f:
        f.truncate(samples*8)
    return dest


def cassette(exe, stereo, seed, show, tmp):
    recorded = np.zeros_like(stereo)
    for channel in range(2):
        source, dest = tmp/f'in{channel}.f32', tmp/f'out{channel}.f32'
        stereo[:, channel].tofile(source)
        flags = [source, RATE, '--encode', '--write', .9, 2, 8]
        if show:
            for t, width in [(27.2, 1.9), (28, .65), (59.4, 2.8), (60.2, 1.3)]:
                flags += ['--drop', SPEED*t/72*len(stereo)/RATE, width, .96]
        flags += ['--tape-noise', seed ^ (42+channel), .001,
                  '--play', dest, SPEED, .5, .8, .12, 7.58, '--head', 1.2, .16, 640, .015,
                  '--eq', 120, '--amp-noise', seed ^ (22+channel), .001, '--nr', 'decode']
        subprocess.run([exe.with_name('degraded_tape'), *map(str, flags)], check=True)
        y = np.fromfile(dest, '<f4', count=len(stereo))
        recorded[:len(y), channel] = y
    # Match both channels together, preserving the stereo image and level changes.
    rms = np.sqrt(np.mean(stereo**2))
    recorded *= min(8, rms/max(1e-8, np.sqrt(np.mean(recorded**2))))
    return recorded


def overdrive(exe, signal, tmp):
    tmp.mkdir()
    # 4x around the nonlinear stage. Both resamplers compensate their FIR delay.
    def convert(src, dest, rate, out):
        subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-f', 'f32le', '-ar', str(rate),
                        '-i', src, '-ar', str(out), '-f', 'f32le', dest], check=True)
    wet = np.zeros_like(signal)
    for ch in range(2):
        raw, high, clip, low = [tmp/f'{key}{ch}.f32' for key in ('volts', 'high', 'clip', 'low')]
        np.clip(2*signal[:, ch], -2, 2).tofile(raw)
        convert(raw, high, RATE, 4*RATE)
        subprocess.run([exe.with_name('diode_study'), str(4*RATE), high, clip], check=True)
        convert(clip, low, 4*RATE, RATE)
        y = np.fromfile(low, '<f4', count=len(signal))
        wet[:len(y), ch] = y
    return wet


def mix(exe, source, start, fields, seed, mode, show, echo, tmp):
    if mode == 'mute':
        return None
    raw = read(source, start, fields*(RATE//50), tmp)
    if not raw or (mode == 'source' and not echo):
        return raw
    x = np.fromfile(raw, '<f4').reshape(-1, 2)
    t = np.arange(len(x), dtype=float)*(72/len(x))
    if mode == 'cassette':
        tape = cassette(exe, x, seed, show, tmp)
        if show:
            wet = np.interp(t, [4, 7, 66, 70], [0, 1, 1, 0]).astype('f')[:, None]
            x += .80*wet*(tape-x)
            for lo, hi in [(25, 30), (57, 62)]:
                part = slice(round(lo*len(x)/72), round(hi*len(x)/72))
                wet = np.interp(t[part], [lo, lo+1, hi-1, hi], [0, .85, .85, 0]).astype('f')[:, None]
                x[part] += wet*(overdrive(exe, x[part], tmp / str(lo))-x[part])
        else:
            x = tape
    if echo is None:
        echo = np.interp(t, [12, 22, 30, 37, 40, 52, 58, 66, 69],
                         [0, .55, .25, .55, 0, 0, .82, 1, 0]).astype('f')[:, None] if show else 0
    taps = np.zeros_like(x)
    for i in range(1, 7):
        delay = i*(RATE//5)
        # Alternate the early side of the stereo return, even for mono sources.
        for ch in range(2):
            offset = delay + (RATE//80 if (ch+i)%2 else 0)
            taps[offset:, ch] += .82**i*x[:-offset, ch]
    x = (x+echo*taps)/np.sqrt(1+echo**2*sum(.82**(2*i) for i in range(1, 7)))
    # Leave headroom for the AAC reconstruction peaks.
    result = tmp/'mix.f32'
    (.89*np.tanh(x)).astype('<f4').tofile(result)
    return result
