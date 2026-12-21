"""Independent numerical checks for the camera and supply studies."""
import argparse
import numpy as np
from PIL import Image


def supply():
    # Sun et al., figs 5 and 7. Approximate readings, not part specifications.
    for temp, uf, esr in [(35, 4.37, 16.9), (80, 4.61, 9.3)]:
        z = esr + 1 / (2j * np.pi * 100 * uf * 1e-6)
        # Example 100 Hz current into an isolated capacitor (peak, not RMS).
        ripple = 100e-6 * abs(z)
        load = ripple * 10**(-59/20) / 2
        print(f'{temp} C  |Z|={abs(z):.2f} ohm, rail={ripple*1e3:.2f} mV, '
              f'load={load*1e6:.2f} uV')
    # Relative changes at 355.8 K, about 288 h, referred to the cooled sample.
    print(f'aged: reactive voltage x{1/.989:.4f}, ESR voltage x{1.18:.2f}')
    assert 53 + 16 + 7 + 500 + 30 == 606 and 14 + 582 + 1 == 597
    print(f'500 clocks at 606 fH: {500*64/606:.4f} us')


def moving():
    # Each field samples alternate rows of a translating sinusoid.
    # Shift in full-frame rows per field. Binomial low pass BEFORE subsampling.
    for f in (128, 160):
        for step in (0, .5):
            y = 2*np.arange(288) + np.arange(8)[:, None] % 2
            def scene(dy):
                return np.cos(2*np.pi*f*(y + dy - step*np.arange(8)[:, None])/576)
            raw = scene(0)
            pre = (scene(-1) + 2*raw + scene(1))/4
            post = (np.roll(raw, -1, 1) + 2*raw + np.roll(raw, 1, 1))/4
            def coefficient(x):
                return np.fft.rfft(x, axis=1)[:, 128]/144
            a, b, c = map(coefficient, (raw, pre, post))
            np.testing.assert_allclose(abs(a), 1, atol=1e-12)
            np.testing.assert_allclose(b, a*np.cos(np.pi*f/576)**2, atol=1e-12)
            np.testing.assert_allclose(c, a*np.cos(np.pi*128/288)**2, atol=1e-12)
            # Remove the known stagger of the 128-cycle lattice.
            p = a*np.exp(-2j*np.pi*128*(np.arange(8)%2)/576)
            drift = np.angle(p[1:]/p[:-1], deg=True)
            expected = -80*step if f == 128 else 180+100*step
            np.testing.assert_allclose(np.exp(1j*np.deg2rad(drift-expected)), 1, atol=1e-12)
            print(f'{f} cycles, shift {step:g}: amplitude {abs(a[0]):.4f} -> '
                  f'{abs(b[0]):.4f} pre / {abs(c[0]):.4f} post, phase {expected%360:.1f} deg')


def edge(row):
    """One rising, centred edge, with flat shoulders on the outer quarters."""
    n = len(row)//4
    if n < 4:
        raise ValueError('edge needs at least 16 samples')
    lo, hi = row[:n].mean(), row[-n:].mean()
    if hi <= lo:
        raise ValueError('expected a rising edge')
    p = (row-lo)/(hi-lo)
    def crossing(level):
        indices = np.flatnonzero((p[:-1] < level) & (p[1:] >= level))
        if len(indices) != 1:
            raise ValueError('ambiguous edge, check alignment or crop')
        i = indices[0]
        return i+(level-p[i])/(p[i+1]-p[i])
    return crossing(.9)-crossing(.1), -p.min()*100, (p.max()-1)*100


def pair(images=None):
    if images:
        rows = []
        for path in images:
            with Image.open(path) as im:
                rgb = np.asarray(im.convert('RGB'), dtype=float)
            rows.append((rgb @ [.299, .587, .114]).mean(axis=0))
        if rows[0].shape != rows[1].shape:
            raise ValueError('match the horizontal scale and crop width')
        for label, row in zip(('direct', 'playback'), rows):
            print(label, '10-90 px, undershoot %, overshoot %:', *edge(row))
        return
    # Known artificial chain. Neither gain is attributed to the NV-RX70B.
    def smooth(x):
        return np.convolve(np.pad(x, 1, mode='edge'), [.25, .5, .25], mode='valid')
    def detail(x):
        return 2*x - smooth(x)
    def paths(x):
        direct = detail(smooth(x))
        tape = smooth(smooth(direct))
        return direct, tape, detail(tape)
    x = np.arange(256)
    profiles = paths(.2+.6*(x >= 128))
    levels = [edge(row) for row in profiles]
    np.testing.assert_allclose(levels[0][1:], [6.25, 6.25])
    assert levels[2][0] < levels[1][0]
    grating = paths(np.cos(2*np.pi*96*x/256))
    for i, name in enumerate(('direct', 'lowpass', 'playback')):
        # 240 interior samples = 90 complete periods, discard FIR boundaries.
        amp = abs(np.fft.rfft(grating[i][8:-8])[90])/120
        g = np.cos(np.pi*96/256)**2
        np.testing.assert_allclose(amp, g*(2-g)*[1, g*g, g*g*(2-g)][i])
        width, under, over = levels[i]
        print(f'{name}: width={width:.3f}, undershoot={under:.3f}%, '
              f'overshoot={over:.3f}%, gain={amp:.5f}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--edge', nargs=2, metavar=('DIRECT_PNG', 'PLAYBACK_PNG'))
    args = parser.parse_args()
    if not args.edge:
        supply()
        moving()
    pair(args.edge)
