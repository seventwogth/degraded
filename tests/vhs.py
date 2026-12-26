"""End-to-end tests for replay, transport, dropout and two-line concealment."""
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

exe = Path(sys.argv[1]).resolve()
H = 1536


def traces(path):
    with path.open() as f:
        return list(csv.DictReader(f))


def check(root):
    def run(name, *args):
        out = root/name
        subprocess.run([exe, '--out', out, '--pal03', *args], check=True)
        return out

    original = run('original', '50i')
    signal = np.fromfile(original/'cvbs.f32', '<f4')[:625*H]
    signal.tofile(root/'source.f32')

    def play(name, profile, *args):
        folder = run(name, 'replay', '--input', root/'source.f32', '--vhs', profile, *args)
        wave = np.fromfile(folder/'playback.f32', '<f4')
        assert np.isfinite(wave).all()
        rows = traces(folder/'vhs.csv')
        assert len(rows) == 576
        assert len(traces(folder/'lines.csv')) == 576
        mask = np.zeros_like(wave, dtype=bool)
        for i, r in enumerate(rows):
            start = int(r['sample'])
            left = 1020 if i == 0 else 252
            right = 732 if i == 575 else 1500
            mask[start+left:start+right] = True
            assert (r['switching']=='1') == (i%288 >= 284)
        np.testing.assert_array_equal(wave[~mask], signal[~mask])
        assert np.any(wave[mask] != signal[mask])
        return wave, rows

    clean, sp = play('clean', 'sp')
    worn, damage = play('worn', 'worn')
    repaired, comp = play('comp', 'worn', '--compensate')
    tracking, bad = play('tracking', 'tracking')
    alternate, player = play('player', 'worn', '--seed', '314')
    _, tape = play('tape', 'worn', '--tape-seed', '815')
    assert np.any(alternate != worn) and np.any(tracking != worn)
    assert any(float(r['contact']) < .05 and not int(r['switching']) for r in bad)
    assert all(int(r['drop_length']) == 0 for r in sp)
    assert float(damage[0]['offset_samples']) > 15 and float(damage[288]['offset_samples']) < -15

    def gaps(rows):
        return [(r['drop_first'], r['drop_length']) for r in rows]
    assert gaps(damage) == gaps(comp) == gaps(player) == gaps(bad)
    assert gaps(tape) != gaps(damage)
    assert all(a['offset_samples'] == b['offset_samples'] for a,b in zip(tape,damage))
    # Explicit rates override the profile. Patch geometry is independent
    # of playback, and a single scar can cross a six-line boundary.
    _, intact = play('intact', 'worn', '--dropouts', '0')
    assert gaps(intact) == gaps(sp)
    _, custom = play('custom', 'sp', '--dropouts', '10')
    _, same = play('same', 'worn', '--dropouts', '10', '--seed', '92')
    _, swapped = play('swapped', 'sp', '--dropouts', '10', '--tape-seed', '2')
    assert gaps(custom) == gaps(same) != gaps(swapped)
    _, scar = play('scar', 'sp', '--vhs-scar', '48.02', '5.05', '.06', '--compensate',
                   '--dropouts', '10')
    assert gaps(scar) == gaps(custom)
    assert sum(int(r['scar_length']) > 0 for r in scar) == 2
    for r in scar:
        if int(r['scar_length']):
            a, b = int(r['drop_first']), int(r['scar_first'])
            covered = set(range(a, a+int(r['drop_length']))) | set(range(b, b+int(r['scar_length'])))
            assert int(r['replaced']) == len(covered)
    assert any(int(custom[i-1]['drop_length']) and int(custom[i]['drop_length']) and
               abs(int(custom[i-1]['drop_first'])-int(custom[i]['drop_first'])) < 60
               for i in range(6,576,6) if i != 288)
    changed = np.zeros_like(signal, dtype=bool)
    for row in comp:
        i = int(row['sample'])+252+int(row['drop_first'])
        n = int(row['replaced'])
        assert n <= int(row['drop_length'])
        if n:
            changed[i:i+n] = True
    assert changed.sum() > 100
    np.testing.assert_array_equal(worn[~changed], repaired[~changed])
    # Weak RF can expose noise instead of a full-scale white or black streak.
    # Measure recovery against the recording, not just the size of the edit.
    assert np.sqrt(np.mean((worn[changed]-repaired[changed])**2)) > .15
    assert np.mean(abs(signal[changed]-repaired[changed])) < .5*np.mean(abs(signal[changed]-worn[changed]))
    patches = [(int(x),int(width)) for x,width in gaps(damage)]
    assert any(a[1] and b[1] and abs(a[0]-b[0]) < 50 for a,b in zip(patches,patches[1:]))

    # The weaker tape should suppress the 2.42 to 2.76 MHz part of a static luma sweep.
    def contrast(data):
        y = data.reshape(-1,H)[22+246:22+256, 252+880:252+916]
        return np.std(y,axis=1).mean()
    assert contrast(worn) < contrast(clean) < contrast(signal)
    play('repeat', 'worn', '--block', '31')
    again = run('again', 'replay', '--input', root/'worn/playback.f32', '--block', '197')
    for item in ('fields.png','decoded.png','lines.csv'):
        assert (again/item).read_bytes() == (root/'worn'/item).read_bytes()
    for item in ('vhs.csv', 'playback.f32'):
        assert (root/'repeat'/item).read_bytes() == (root/'worn'/item).read_bytes()
    np.testing.assert_array_equal(signal, np.fromfile(root/'source.f32','<f4'))

    # Watch the same 8-field PAL sequence twice. The drum keeps alternating,
    # but the startup error should decay instead of stamping every field.
    repeated = root/'twice.f32'
    repeated.write_bytes((original/'cvbs.f32').read_bytes()*2)
    path = run('settle', 'replay', '--input', repeated, '--vhs', 'worn',
               '--seed', '72', '--tape-seed', '702')
    log = traces(path/'vhs.csv')
    head = np.array([float(r['offset_samples']) for r in log[::288]])
    assert len(head) == 16 and np.mean(abs(head[-6:])) < .6*np.mean(abs(head[:2]))
    # A high incident rate exercises the optional transport disturbances.
    path = run('incidents', 'replay', '--input', repeated, '--vhs', 'worn',
               '--seed', '72', '--tape-seed', '702', '--instability', '.6', '--event-rate', '12')
    incidents = traces(path/'vhs.csv')
    assert gaps(log) == gaps(incidents)
    for key in ('slip', 'fade'):
        levels = np.array([float(r[key]) for r in incidents])
        assert np.isfinite(levels).all() and levels.min() == 0 and levels.max() > .1
    # Two equal-width CCD highlights of different heights. No light in
    # other columns. Rectangular sources are constant in the interiors.
    photo = np.zeros((576,768),np.uint8)
    # Align both rectangles to the 256-row grid (9 input rows per 4 samples).
    photo[198:234, 100:160] = 255
    photo[198:207, 420:480] = 255
    Image.fromarray(photo).save(root/'spots.png')
    spots = run('spots', 'image', '--image', root/'spots.png', '--ccd-smear', '.2')
    with Image.open(spots/'decoded.png') as image:
        rgb = np.asarray(image)
    r = rgb[72,:,0].astype(float)/255
    assert abs((r[210]/r[730])**2.2 - 4) < .2
    assert r[450] == 0
    for flags in (['--vhs','sp'], ['--pal03','50i','--compensate'], ['--pal03','50i','--chroma-2h'],
                  ['--pal03','50i','--vhs','unknown'],
                  ['--pal03','50i','--dropouts','0'], ['--pal03','50i','--vhs','sp','--dropouts','11'],
                  ['--pal03','50i','--tracking-um','0'], ['--pal03','50i','--vhs','sp','--tracking-um','50'],
                  ['--pal03','50i','--vhs','sp','--vhs-scar','1','1','0'],
                  ['--pal03','50i','--vhs','sp','--vhs-scar','1','13','1']):
        assert subprocess.run([exe,*flags,'--out',root/'invalid'],stderr=subprocess.DEVNULL).returncode == 2


with tempfile.TemporaryDirectory() as folder:
    check(Path(folder))
