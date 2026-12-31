"""Fixed-grid coverage, deterministic trace and independent concealment masks."""
import csv
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np

H, F, W = 1536, 480000, 1248
exe = Path(sys.argv[1]).resolve()


def scar(line, x, radius=20.5):
    track = int(line >= 314)
    step, advance = 4850/24e6, 23.39/50
    sin = .049 / advance
    a = ((line-1)*H-track*F+252+x)*step
    return ['--vhs-scar', str(track*advance+a*np.sqrt(1-sin*sin)), str(a*sin), str(radius*step)]


def verify(row, changed):
    # Independently mark the two interpolation taps on the recorded grid.
    n = int(row['sample'])//H+1
    j = np.arange(W)
    raw = np.zeros(W, bool)
    for key in ('drop', 'scar'):
        start = int(row[key+'_first'])
        raw[start:start+int(row[key+'_length'])] = True
    y = raw.copy()
    y[1:] |= raw[:-1]
    p = j-float(row['offset_samples'])-float(row['slope'])*(j/W-.5)
    def mapped(mask, pos):
        pos = np.clip(pos, 0, W-1)
        return mask[np.floor(pos).astype(int)] | mask[np.ceil(pos).astype(int)]
    # Sum over FIR support; available 2H history excludes the first two
    # rows of each field and the unused half of 23 when reading line 25.
    valid = (n not in (23, 24, 336, 337)) & (j >= (768 if n == 25 else 0))
    if n == 623:
        valid &= j < 480
    union = np.zeros(W, bool)
    for channel, expected in (
            ('y', np.convolve(mapped(y, p).astype(int), np.ones(97), 'same') > 0),
            ('c', mapped(raw, p-float(row['delay_c'])))):
        actual = np.zeros(W, bool)
        for key in (channel+'0', channel+'1'):
            actual[int(row[key]):int(row[key+'_end'])] = True
        np.testing.assert_array_equal(actual, expected & valid, err_msg=f'{n} {channel}')
        union |= actual
    assert int(row['replaced']) == union.sum()
    start = int(row['sample'])+252
    changed[start:start+W] = union


def check(root):
    subprocess.run([exe, '--pal03', 'black', '--out', root/'black'], check=True)
    source = np.fromfile(root/'black/cvbs.f32', '<f4')[:2*F]
    for line in [*range(23, 311), *range(336, 624)]:
        start = (line-1)*H+252
        source[start+(768 if line == 23 else 0):start+(480 if line == 623 else W)] = .455

    def play(name, data, *args, reject=False):
        data.tofile(root/'input.f32')
        out = root/name
        result = subprocess.run([exe, '--pal03', 'replay', '--input', root/'input.f32',
                                 '--vhs', 'worn', '--out', out, *args], capture_output=True)
        err = result.stderr.decode()
        if reject:
            assert result.returncode == 1 and not (out/'playback.f32').exists(), err
            assert 'Incomplete VHS' in err or 'No tape created' in err
            return
        assert result.returncode == 0, (name, err)
        counts = {k:int(v) for k,v in re.findall(r'(\w+)=(\d+)', err)}
        assert sum(counts[k] for k in ('picture','blanking','bypass','unknown')) == len(data)
        with (out/'vhs.csv').open() as stream:
            rows = list(csv.DictReader(stream))
        samples = np.fromfile(out/'playback.f32', '<f4')
        assert len(samples) == len(data)
        return samples, rows, counts

    clean, default_rows, full = play('clean', source, '--dropouts', '0', '--vhs-strict')
    assert 'rf_events' not in default_rows[0]
    assert full['picture'] == 576*W-1536 and full['blanking'] == 242688
    partial = source.copy().reshape(-1,H)
    partial[313:,134:188] = 0
    tape = root/'partial.dgv'
    copied, _, report = play('lost', partial.ravel(), '--vhs-save', tape)
    loaded = subprocess.run([exe, '--pal03','tape','--input',tape,'--vhs-strict',
                             '--out', root/'strict-tape'], capture_output=True)
    assert loaded.returncode == 1 and b'unknown=480000' in loaded.stderr
    assert report['unknown'] == F and report['picture'] == 288*W-768
    np.testing.assert_array_equal(copied[F:], partial.ravel()[F:])
    play('strict', partial.ravel(), '--vhs-strict', reject=True)
    partial[:,134:188] = 0
    play('none', partial.ravel(), reject=True)
    for name, data in [('cut',source[51*H:]), ('shift',np.insert(source[:-1],100*H,0))]:
        _, _, report = play(name, data)
        if name == 'cut':
            assert report['unknown'] == F-51*H and report['bypass'] == 0
        else:
            assert report['bypass'] == (310-100)*W and report['unknown'] == 1
        play(name+'-strict', data, '--vhs-strict', reject=True)

    def paired(name, data, *args):
        original, _, _ = play(name, data, *args)
        repaired, rows, _ = play(name+'-truth', data, *args, '--vhs-truth')
        mask = np.zeros_like(data, bool)
        for r in rows:
            if int(r['drop_length']) or int(r['scar_length']) or int(r['replaced']):
                verify(r, mask)
        np.testing.assert_array_equal(original[~mask], repaired[~mask])
        assert np.any(repaired[mask] != original[mask])
        return original, repaired, rows

    # The envelope detector sees the same pre-limiter waveform with and
    # without the optional map-based concealment after demodulation.
    defect = ['--vhs-detect', '--dropouts', '0', *scar(110, 600, 65.5)]
    _, detected, _ = play('detected', source[:F], *defect)
    _, labelled, _ = play('detected-truth', source[:F], *defect, '--vhs-truth')
    assert not any(int(r['replaced']) for r in detected)
    assert any(int(r['replaced']) for r in labelled)
    for x, y in zip(detected, labelled, strict=True):
        assert all(x[k] == y[k] for k in x if k.startswith('rf_'))
    event = detected[110-23]
    assert int(event['rf_events']) == 1 and int(event['rf_loss_samples']) == 0
    assert 5 <= int(event['rf_first'])-int(event['scar_first']) <= 15
    assert 90 < int(event['rf_drop_samples']) <= 131
    assert 0 < float(event['rf_min']) < .2 < float(event['rf_rms'])

    flags = ['--dropouts', '0', *scar(307, 600)]
    off, truth, rows = paired('grey', source[:F], *flags)
    old, _, _ = play('legacy', source[:F], *flags, '--compensate')
    row = rows[307-23]
    # Locked, seed 1. The zero-gain unlock branch must still advance the RNG.
    np.testing.assert_allclose([float(row[k]) for k in ('offset_samples','slope','delay_c')],
                               [22.65958505389917,-.7102168798446655,7.840132639408112],
                               rtol=0, atol=1e-10)
    assert int(row['scar_first']) == 580 and int(row['scar_length']) == 41
    start = 306*H+252
    def rms(x, ref):
        return np.sqrt(np.mean((x[start:start+W]-ref[start:start+W])**2))*1000
    peak = np.argmax(abs(off[start:start+W]-clean[start:start+W]))
    print('grey peak',peak,'RMS mV off/legacy/truth',*[rms(x,clean) for x in (off,old,truth)])
    assert int(row['y0']) <= peak < int(row['y0_end'])
    assert rms(truth,clean) < rms(off,clean)
    # A bright moving edge in the 2H history biases the replacement.
    moving = source[:F].copy()
    moving[start-2*H+590:start-2*H+900] = .03
    reference, _, _ = play('edge-clean', moving, '--dropouts', '0')
    before, after, _ = paired('edge', moving, *flags)
    print('edge RMS mV off/truth',rms(before,reference),rms(after,reference))
    assert rms(after,reference) > rms(before,reference)
    _, _, rows = paired('edges', source, '--dropouts','10', *scar(623, 460, 42))
    assert int(rows[-1]['scar_length']) and float(rows[288]['offset_samples']) < 0
    for line, x in ((23,800), (24,600), (25,720), (336,600), (337,600)):
        _, trace, _ = play('history'+str(line), source, '--dropouts','0','--vhs-truth',
                           *scar(line,x))
        row = next(r for r in trace if int(r['scar_length']))
        assert int(row['sample']) == (line-1)*H
        if line != 25:
            assert not int(row['replaced'])
        else:
            assert int(row['y0']) == 768
    # Centre an explicit defect on top of a random one.
    r = next(r for r in rows if int(r['drop_length']) and int(r['replaced']))
    n = int(r['sample'])//H+1
    _, _, overlap = paired('overlap', source, '--dropouts','10',
                           *scar(n,int(r['drop_first'])+int(r['drop_length'])//2))
    assert any(int(r['drop_length']) and int(r['scar_length']) for r in overlap)


with TemporaryDirectory() as folder:
    check(Path(folder))
