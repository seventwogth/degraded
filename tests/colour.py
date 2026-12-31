"""PAL burst phase, sign and recovery against an independent 8-field source."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

from pal625_reference import H, N, black


def wrap(angle):
    return np.angle(np.exp(1j*angle))


def rms_deg(angle):
    return np.degrees(np.mean(wrap(angle)**2)**.5)


def source():
    x = black().reshape(-1, H)
    # Flat luma with both chroma axes present. Use absolute time, including
    # blanking and the two truncated picture lines at the frame boundary.
    for i in range(len(x)):
        line = i%625+1
        if 23 <= line <= 310 or 336 <= line <= 623:
            left, right = (1020 if line == 23 else 252), (732 if line == 623 else 1500)
            t = i*H+np.arange(left, right, dtype=np.int64)
            phase = 2*np.pi*((t*709379)%N)/N
            x[i, left:right] = .35+.08*np.sin(phase)+(-1)**i*.12*np.cos(phase)
    return x


def plot(out, data, start, stop):
    rows = data[start-36:stop+155]
    im = Image.new('RGB', (4*len(rows), 260), 'white')
    draw = ImageDraw.Draw(im)
    draw.rectangle((144, 0, 144+4*(stop-start)-1, 259), fill='#feebda')
    draw.text((6, 4), 'Phase error (rad), -pi to +pi', fill='black')
    draw.text((6, 150), 'Saturation (0 to 1)', fill='black')
    for y in (84, 250):
        draw.line((0, y, im.width, y), fill='#aab4c0')
    for i, row in enumerate(rows):
        if row['c_sync']:
            y = 84-19*row['c_phase']
            draw.ellipse((4*i, y-1, 4*i+2, y+1), fill='#134977')
        draw.line((4*i, 250, 4*i, 250-78*row['saturation']), fill='#187a65')
    im.save(out/'colour.png')


def check(exe, root):
    root.mkdir(exist_ok=True, parents=True)
    signal = source()
    active = np.flatnonzero(np.isin(np.arange(N//H)%625, np.r_[22:310, 335:623]))
    sign = (-1.)**active
    burst = np.abs(signal[:, 134:188]).max(axis=1) > .1

    def receive(name, x, *args):
        folder = root/name
        path = root/(name+'.f32')
        x.tofile(path)
        subprocess.run([exe, '--out', folder, '--pal03', 'replay', '--input', path,
                        '--pll', *args], check=True)
        data = np.genfromtxt(folder/'lines.csv', names=True, delimiter=',')
        np.testing.assert_array_equal(data['line'], active%625+1)
        np.testing.assert_array_equal(data['field'], np.repeat(np.arange(1, 9), 288))
        rows = np.tile(np.arange(288)*2, 8)+np.repeat(np.arange(8)%2, 288)
        np.testing.assert_array_equal(data['row'], rows)
        for key in ('h_sync', 'v_sync', 'parity_sync', 'field_id', 'h_locked'):
            assert data[key].all(), key
        assert data['v_locked'][288:].all()
        valid = data['c_sync'] == 1
        np.testing.assert_array_equal(np.isfinite(data['c_reference']), valid)
        np.testing.assert_array_equal(data['pal_sign'], np.where(valid, sign, 0))
        phase = wrap(data['c_reference'][valid]-data['c_predict'][valid])
        np.testing.assert_allclose(phase, data['c_phase'][valid], atol=6e-9, rtol=0)
        rms = rms_deg(phase[data['c_locked'][valid] == 1])
        print(f'{name}: {valid.sum()} measured pairs, locked phase RMS {rms:.6f} deg')
        assert rms <= 2
        return data, np.asarray(Image.open(folder/'fields.png'))

    ideal, _ = receive('ideal', signal)
    paired = burst[active] & burst[active-1]
    np.testing.assert_array_equal(ideal['c_sync'], paired)
    # Evaluate the independent TX sine at the actual fractional gate
    # time. Rounding to the nominal line would include H timing error.
    gate = ideal['h_predict']+160.5*ideal['h_period']/H
    angle = 2*np.pi*709379*gate/N
    absolute = rms_deg(ideal['c_predict'][paired]-angle[paired])
    print(f'Clean prediction vs TX: {absolute:.6f} deg')
    assert absolute <= 2
    clean, rgb = receive('physical', signal, '--physical')
    np.testing.assert_array_equal(clean['c_sync'], paired)
    first, length = 625+335+40, 72
    a, b = np.searchsorted(active, [first, first+length])
    signal[first:first+length, 134:188] = 0
    for ppm in (-40, 40):
        name = f'loss{ppm}'
        data, recovered = receive(name, signal, '--physical', '--colour-ppm', str(ppm))
        plot(root/name, data, a, b)
        want = paired.copy()
        want[a:b+1] = False
        np.testing.assert_array_equal(data['c_sync'], want)
        assert data['c_locked'][a-1] and not data['c_locked'][a+14:b].any()
        assert not data['saturation'][a:b].any()
        grey = recovered[a:b, 160:-160]
        assert not np.ptp(grey, axis=2).any()
        # Compare spatially averaged luma in the flat patch, avoiding
        # active-window edges and residual colour ripple in monochrome.
        reference = rgb[a:b, 160:-160].mean(axis=1) @ [.299, .587, .114]
        error = abs(grey[:, :, 0].mean(axis=1)-reference).max()
        assert error <= 2, error
        lock = np.flatnonzero(data['c_locked'][b:b+100])[0]
        full = np.flatnonzero(data['saturation'][b:b+180] >= .9)[0]
        assert 8 <= lock < full
        assert not data['saturation'][b:b+lock].any()
        assert data['saturation'][b+lock] > 0
        swing = np.ptp(recovered[b+full, 160:-160].mean(axis=0))
        control = np.ptp(rgb[b+full, 160:-160].mean(axis=0))
        assert control > 20 and .85 <= swing/control <= .95
        print(f'{ppm:+} ppm: lock +{lock} H, 90% +{full} H, max luma error {error:.4f} codes')


if __name__ == '__main__':
    if len(sys.argv) == 3:
        check(sys.argv[1], Path(sys.argv[2]))
    else:
        with tempfile.TemporaryDirectory() as folder:
            check(sys.argv[1], Path(folder))
