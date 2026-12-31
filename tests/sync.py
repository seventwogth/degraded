"""Blind PAL H/V recovery on an independent monochrome waveform."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

from pal625_reference import black, H, F


def trace(folder, lines):
    # Break the curve at missing observations. Keep the original CSV and
    # decoded raster next to this overview for sample-level inspection.
    plot = Image.new('RGB', (1170, 360), 'white')
    draw = ImageDraw.Draw(plot)
    for i, (ref, scale) in enumerate([('h', 400), ('v', 500)]):
        y = 90+180*i
        draw.text((10, y-82), f'{ref.upper()} phase, +/-{scale} samples', fill='black')
        draw.line((8, y, 1160, y), fill='#b0b5bd')
        last = None
        for j, row in enumerate(lines):
            x = 8+1152*j/len(lines)
            if not row[ref+'_sync']:
                draw.line((x, y-70, x, y+70), fill='#fcd6bc')
                last = None
                continue
            point = (x, y-70*row[ref+'_phase']/scale)
            if last:
                draw.line((*last, *point), fill='#124a82', width=2)
            last = point
    plot.save(folder/'phase.png')


def check(exe, root):
    root.mkdir(exist_ok=True, parents=True)
    x = black().reshape(-1, H)
    # Leave the broad V pulses intact when erasing the burst windows.
    x[x[:, 134] > -.2, 134:188] = 0
    for i in range(len(x)):
        if 23 <= i%625 < 310 or 335 <= i%625 < 622:
            x[i, 300:1450] = (.2 if i%32 else .55)
            x[i, 450:1350:90] = .65
    x = x.ravel()
    # Cut into a line. Two opposite quarter-line steps are applied in
    # active video, away from sync. Keep the waveform length unchanged.
    offset = 51*H+319
    gaps = [(335+60, 1), (335+110, 3), (625+65, 10), (625+140, 50)]
    for start, length in gaps:
        for j in range(start, start+length):
            x[j*H:j*H+113] = 0
    x[3*F:3*F+5*H//2] = 0
    a, b = 1250+313+70, 1875+70
    cut, restore = a*H-500, b*H-500
    x = np.concatenate((x[offset:cut], np.zeros(H//4, '<f4'), x[cut:restore],
                        x[restore+H//4:]))
    source = root/'mono.f32'
    x.astype('<f4').tofile(source)
    subprocess.run([exe, '--pal03', 'replay', '--input', source, '--physical',
                    '--rx-ppm', '50', '--block', '767', '--out', root], check=True)
    lines = np.genfromtxt(root/'lines.csv', delimiter=',', names=True)
    trace(root, lines)
    assert len(lines) == 7*288
    ids = np.arange(1, 8)
    parity = np.repeat(ids%2, 288)
    np.testing.assert_array_equal(lines['row'], 2*np.tile(np.arange(288), 7)+parity)
    np.testing.assert_array_equal(lines['field'], 1+parity)
    assert not lines['field_id'].any() and not lines['c_sync'].any()
    for ref in ('h', 'v'):
        valid = lines[ref+'_sync'].astype(bool)
        observed, predicted = lines[ref+'_edge'], lines[ref+'_predict']
        np.testing.assert_array_equal(np.isfinite(observed), valid)
        np.testing.assert_allclose((observed-predicted)[valid], lines[ref+'_phase'][valid],
                                   atol=6e-7, rtol=0)
    # The fourth field is labelled by holdover only. The fifth and
    # sixth have real groups, the latter must have regained lock.
    np.testing.assert_array_equal(lines['v_sync'], np.repeat(ids != 3, 288))
    np.testing.assert_array_equal(lines['parity_sync'], lines['v_sync'])
    fields = lines[::288]
    assert fields['v_locked'][1] and not fields['v_locked'][2:4].any()
    assert fields['v_locked'][4], fields['v_phase']
    print('V after missing group, phase (ticks):', fields['v_phase'])
    index = lines['line'].astype(int)-1 + 625*np.repeat(ids//2, 288)
    missing = np.zeros(len(index), bool)
    for start, length in gaps:
        missing |= (index >= start) & (index < start+length)
        i = np.searchsorted(index, start+length)
        assert np.all(np.diff(lines['h_predict'][i-length-1:i]) > H-1)
        assert np.all(np.abs(lines['h_period'][i-length:i]-H) < .1)
        if length == 50:
            assert lines['h_locked'][i-1] == 0
            assert lines['h_period'][i-1] < lines['h_period'][i-length]-.01
        back = 1+np.flatnonzero(lines['h_locked'][i:i+32] * lines['h_sync'][i:i+32])[0]
        print(f'{length} H missing, lock on good line {back}')
        assert back <= 16
    np.testing.assert_array_equal(lines['h_sync'] == 0, missing)
    for start, jump in ((a, H//4), (b, -H//4)):
        i = np.searchsorted(index, start)
        phase = lines['h_phase'][i]
        assert abs(phase-jump) < 1, phase
        back = 1+np.flatnonzero(lines['h_locked'][i:i+220])[0]
        print(f'{jump} ticks, lock on good line {back}')
        assert 8 < back <= 220
    # Compare measured times with independent source events, allowing
    # for the finite video driver delay measured before the first fault.
    expected = index*H-offset+((index >= a) & (index < b))*(H//4)
    delay = lines['h_edge']-expected
    residual = delay[~missing]-np.median(delay[:25])
    rms = np.sqrt(np.mean(residual**2))
    print(f'H edge residual RMS {rms:.6f}, peak {np.max(abs(residual)):.6f} ticks')
    assert rms < .1 and np.max(abs(residual)) < 1


if __name__ == '__main__':
    if len(sys.argv) == 3:
        check(sys.argv[1], Path(sys.argv[2]))
    else:
        with tempfile.TemporaryDirectory() as folder:
            check(sys.argv[1], Path(folder))
