"""Black-box reference for BT.1700 B, Tables 1-3 and Figs. 3, 4, 8."""
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

exe = Path(sys.argv[1]).resolve()
H, F, N = 1536, 480000, 3840000


def black():
    # Use absolute sync events and masks, independent of C line layout.
    x = np.zeros(N, dtype='<f4')
    sync = set(range(0, N, H))
    for origin in range(0, N, F):
        for delta in range(-160, 320, 32):
            n = (origin + delta*24) % N
            sync.discard(n)
            width = 27.3 if 0 <= delta < 160 else 2.35
            x[n:n+round(width*24)] = -.3
    for n in sync:
        x[n:n+113] = -.3
    burst = np.ones(2500, dtype=bool)
    for origin, start in zip(range(0, 2500, 625), (-3, -4, -3, -4)):
        burst[(origin+start+np.arange(9)) % 2500] = False
        middle = origin + (309 if start == -3 else 310)
        burst[middle:middle+9] = False
    lines = np.flatnonzero(burst)
    t = lines[:, None]*H + np.arange(134, 188)
    # One colour cycle contains an integer number of subcarrier cycles.
    phase = 2*np.pi*((t*709379) % N)/N
    x[t] = .15*np.sin(phase + (-1.)**lines[:, None]*np.deg2rad(135))
    return x


def run(root, name, mode, *args):
    out = root/name
    subprocess.run([exe, '--out', out, '--pal03', mode, *args], check=True)
    return out


def verify(out, offset=0):
    with (out/'lines.csv').open() as stream:
        rows = list(csv.DictReader(stream))
    origins = list(range(((offset+F-1)//F)*F, N, F))
    assert len(rows) == len(origins)*288
    for j, origin in enumerate(origins):
        field = origin//F
        for k, row in enumerate(rows[j*288:j*288+288]):
            line = (336 if field % 2 else 23)+k
            start = (625*(field//2) + line-1)*H
            assert int(row['field']) == field+1 and int(row['line']) == line
            assert int(row['origin']) == origin-offset and int(row['sample']) == start-offset
            assert int(row['row']) == 2*k + field%2
            angle = float(row['phase_rad'])-np.deg2rad(field*135)
            assert abs(np.exp(1j*angle)-1) < 1e-6


def read(out, name='decoded'):
    with Image.open(out/(name+'.png')) as image:
        return np.array(image)


def check_patch(root):
    def receive(name, *args):
        out = run(root, name, 'replay', '--input', root/'50i/cvbs.f32', *args)
        with (out/'lines.csv').open() as stream:
            rows = list(csv.DictReader(stream))
        assert len(rows) == 8*288
        return rows

    # 55..75 ms straddles the fourth field's vertical sync group.
    cut = ['--cvbs', 'cut', '55', '20']
    rows = receive('cut', *cut)
    assert all(r['v_sync'] == ('0' if r['field'] == '4' else '1') for r in rows)
    assert all(r['h_sync'] == '0' and r['state'] == 'no_burst'
               for r in rows if 56*24000 < int(r['sample']) < 74*24000)
    i = next(i for i,r in enumerate(rows) if int(r['sample']) >= 75*24000)
    assert rows[i]['h_sync'] == '1' and rows[i]['state'] == 'acquiring'
    assert rows[i+1]['state'] == 'color'
    assert 0 < float(rows[i+1]['saturation']) < float(rows[i+40]['saturation']) < 1

    # Reversing two stages changes the voltage seen in the burst window.
    sine = ['--cvbs', 'sine', '4435000', '.055']
    window = ['--cvbs', 'window', '40', '60']
    before = receive('before', *sine, *cut, *window)
    after = receive('after', *cut, *sine, *window)
    assert before[:576] == after[:576] == rows[:576]
    assert all(float(r['burst_V']) == 0 for r in before[864:1050])
    assert all(abs(float(r['burst_V'])-.055) < .0001 for r in after[864:1050])
    assert before[-1]['v_sync'] == after[-1]['v_sync'] == '1'

    patch = ['--cvbs', 'feedback', '64.5', '.29', '--cvbs', 'noise', '.006', '72', *window]
    assert receive('loop', *patch) == receive('blocks', *patch, '--block', '701')
    assert (root/'loop/fields.png').read_bytes() == (root/'blocks/fields.png').read_bytes()


def check_pll(root):
    def receive(name, *args, source=None):
        out = run(root, name, 'replay', '--input', source or root/'50i/cvbs.f32', '--pll', *args)
        with (out/'lines.csv').open() as stream:
            return list(csv.DictReader(stream))

    zero = receive('pll-zero')
    assert len(zero) == 8*288
    assert all(r['h_locked'] == r['v_sync'] == '1' and int(r['sample']) % H == 0 for r in zero)
    assert [int(r['field']) for r in zero[::288]] == list(range(1,9))

    args = ['--tx-ppm', '-130', '--rx-ppm', '240', '--cvbs', 'unsync', '40', '54']
    rows = receive('pll-loss', *args)
    assert rows == receive('pll-blocks', *args, '--block', '997')
    assert (root/'pll-loss/fields.png').read_bytes() == (root/'pll-blocks/fields.png').read_bytes()
    assert len(rows) == len(zero)
    assert all(r['h_locked'] == r['v_sync'] == '0' for r in rows[600:1152])
    # During free run the waveform still contains the picture.
    assert read(root/'pll-loss', 'fields')[700:1080].std() > 20
    free = H/1.000240
    # The stored correction decays exponentially, including blanking lines.
    residual = [float(rows[i]['h_period'])-free for i in (700,1120,1300)]
    assert 0 < residual[2] < residual[1] < residual[0] and residual[2] < 1e-5
    returning = next(i for i,r in enumerate(rows) if int(r['sample']) >= 94*24000 and r['h_sync']=='1')
    assert abs(float(rows[returning]['h_phase'])) > 250
    locked = next(i for i in range(returning,len(rows)) if rows[i]['h_locked']=='1')
    assert 50 < locked-returning < 270
    assert all(r['h_locked'] == r['v_sync'] == '1' for r in rows[-576:])

    # Check accumulated time and frequency with both signs of clock error.
    fast = receive('pll-fast', '--tx-ppm', '500', '--rx-ppm', '-125')
    for data,rate in ((rows,.999870), (fast,1.000500)):
        last = data[-288:]
        period = np.mean([float(r['h_period']) for r in last])
        assert abs(period-H/rate) < .0002
        assert abs(int(last[0]['origin'])-7*F/rate) <= 1
        assert max(abs(float(r['h_phase'])) for r in last) < .1
        assert sum(r['state']=='color' for r in last) >= 286

    # A phase step in an external capture, with no timing hints to the receiver.
    x = np.fromfile(root/'50i/cvbs.f32', dtype='<f4')
    shifted = root/'shifted.f32'
    offset = 1733
    np.concatenate((x[offset:3*F], np.zeros(170, dtype='<f4'), x[3*F:])).tofile(shifted)
    step = receive('pll-step', source=shifted)
    assert int(step[0]['field']) == 2
    assert max(float(r['h_phase']) for r in step) > 65
    assert int(step[-1]['origin']) == 7*F+170-offset
    assert step[-1]['h_locked'] == '1'

    # Remove each reference on the transmitter side, spanning one V group.
    # Hold the other two oscillators to their own measurements.
    def locked(group, key):
        return all(r[key+'_locked']=='1' for r in group)

    assert locked(zero[576:], 'v') and locked(zero[576:], 'c')
    for ref, key, other in [('burst','c','hv'), ('v','v','hc'), ('h','h','vc')]:
        name = 'loss-'+key
        data = receive(name, '--omit-'+ref, '70', '35', '--v-ppm', '350',
                       '--rx-ppm', '3', '--colour-ppm', '40')
        lost = data[4*288:5*288]
        assert all(r[key+'_locked']=='0' for r in lost)
        assert all(locked(lost,k) for k in other)
        if key == 'v':
            assert all(r['v_sync']=='0' for r in lost)
            assert abs(float(data[5*288-1]['v_error'])) > .1
            assert data[6*288]['v_sync']=='1' and data[6*288]['v_locked']=='0'
        elif key == 'c':
            rgb = read(root/name, 'fields')
            assert np.all(np.ptp(rgb[4*288:5*288],axis=2)==0)
            assert np.any(rgb[-288:,:,0]!=rgb[-288:,:,2])
            assert abs(float(lost[-1]['c_hz'])-4433618.75*1.00004) < 2
            assert abs(float(data[-1]['c_hz'])-4433618.75) < 1
        else:
            assert all(r['h_sync']=='0' for r in lost)
        if key != 'v':
            assert locked(data[-288:],key)

    # Initial colour acquisition must not be a prerequisite for luma.
    mono = receive('cold-mono','--omit-burst','0','160')
    assert len(mono)==8*288 and locked(mono[-288:], 'v')
    assert all(r['c_locked']=='0' for r in mono)
    assert read(root/'cold-mono','fields').std() > 20


def check_mixer(root):
    a,b = root/'50i/cvbs.f32',root/'zero/cvbs.f32'
    args = ['--input',a,'--mix-b',b,'--tx-ppm','-65','--b-ppm','85','--b-offset-ms','0.019',
            '--mix-point','30','0','--mix-point','45','1','--mix-point','95','1',
            '--mix-point','110','0']
    first = run(root,'mix','replay',*args)
    again = run(root,'mix-alt','replay',*args,'--block','1319')
    for name in ['fields.png','lines.csv']:
        assert (first/name).read_bytes()==(again/name).read_bytes()
    with (first/'lines.csv').open() as f:
        rows = list(csv.DictReader(f))
    for start,stop,src in [(18,28,'a'),(70,92,'b'),(135,155,'a')]:
        group = [r for r in rows if start*24000 < int(r['sample']) < stop*24000]
        assert len(group)>100 and all(r['h_locked']=='1' for r in group)
        assert max(abs(float(r[src+'_edge'])) for r in group)<1
        assert all(float(r['mix_b'])==int(src=='b') for r in group)
    assert any(.4<float(r['mix_b'])<.6 for r in rows)
    # Both sync and burst voltages must take part in the sum.
    blend = run(root,'mix-scope','replay','--input',a,'--mix-b',b,'--b-ppm','0',
                '--b-offset-ms','0.01','--mix-point','0','.2','--mix-point','1','0')
    scope = np.genfromtxt(blend/'scope.csv',delimiter=',',names=True)
    gain = .2*(1-np.arange(H)/24000)
    expected = (1-gain)*np.fromfile(a,'<f4',H)+gain*np.fromfile(b,'<f4',H+240)[240:]
    np.testing.assert_allclose(scope['channel_V'],expected,rtol=0,atol=1e-9)
    for extra in [['--mix-point','1','1.1'],['--mix-point','0','1','--mix-point','0','0']]:
        assert subprocess.run([exe,'--pal03','black','--mix-b',b,*extra],stderr=subprocess.DEVNULL).returncode==2


def check(root):
    expected = black()
    b = run(root, 'zero', 'black')
    verify(b)
    raw = np.fromfile(b/'cvbs.f32', dtype='<f4')
    np.testing.assert_allclose(raw, expected, atol=2e-8, rtol=0)
    assert not read(b, 'fields').any()
    # External waveform, beginning in the middle of a field.
    offset = F+1733
    expected[offset:].tofile(root/'independent.f32')
    replay = run(root, 'independent', 'replay', '--input', root/'independent.f32',
                 '--block', '743')
    verify(replay, offset)
    assert not read(replay, 'fields').any()

    mask = np.zeros((625, H), bool)
    mask[22, 1020:1500] = True
    mask[23:310, 252:1500] = True
    mask[335:622, 252:1500] = True
    mask[622, 252:732] = True
    active = np.tile(mask.ravel(), 4)
    assert active.sum() == 4*(574*1248+2*480)
    outputs = []
    for mode in ('50i', '25p'):
        out = run(root, mode, mode, '--display')
        verify(out)
        cvbs = np.fromfile(out/'cvbs.f32', dtype='<f4')
        np.testing.assert_array_equal(cvbs[~active], raw[~active])
        frame = read(out)
        fields = read(out, 'fields')
        assert fields.shape == (2304, 1248, 3)
        np.testing.assert_array_equal(frame[::2], fields[-576:-288])
        np.testing.assert_array_equal(frame[1::2], fields[-288:])
        assert not frame[0, :768].any() and not frame[-1, 480:].any()
        # Midline of the bright diagonal, compensated for its known slope.
        for f in range(8):
            y = 180+f%2
            profile = fields[288*f+y//2] @ [.299, .587, .114]
            x = np.flatnonzero(profile > 210).mean()
            tick = f if mode == '50i' else f-f%2
            assert abs(x - (190+y+16*tick)) < .6, (f, x)
        outputs.append(cvbs)
    for name, levels in [('quantized', 4), ('bayer', 2), ('floyd', 2), ('ascii', 2)]:
        preview = read(root/'50i', name)
        assert preview.shape == (576, 768) and np.unique(preview).size == levels
    glyphs = (root/'50i/ascii.txt').read_text().splitlines()
    assert len(glyphs) == 36 and all(len(line) == 96 for line in glyphs)
    different = (outputs[0]!=outputs[1]).reshape(8,F)
    assert not different[::2].any() and different[1::2].any(axis=1).all()
    check_patch(root)
    check_pll(root)
    check_mixer(root)
    clean = run(root, 'no-title', '50i', '--no-title')
    changed = np.fromfile(clean/'cvbs.f32', dtype='<f4') != outputs[0]
    assert changed.any() and not changed[~active].any()
    assert (clean/'lines.csv').read_bytes() == (root/'50i/lines.csv').read_bytes()
    again = run(root, 'again', 'replay', '--input', root/'50i/cvbs.f32', '--block', '1', '--crt-video')
    movie = np.fromfile(again/'crt.rgb', np.uint8).reshape(8,576,768,3)
    np.testing.assert_array_equal(movie[-1], read(root/'50i', 'crt'))
    assert all(np.any(a != b) for a, b in zip(movie, movie[1:]))
    # The next field must not be visible to a short, independently decoded prefix.
    outputs[0][:4*F].tofile(root/'prefix.f32')
    prefix = run(root, 'prefix', 'replay', '--input', root/'prefix.f32', '--display')
    np.testing.assert_array_equal(movie[3], read(prefix, 'crt'))
    for name in ('lines.csv', 'fields.png', 'decoded.png', 'crt.png', 'ascii.txt'):
        assert (again/name).read_bytes() == (root/'50i'/name).read_bytes()
    # 4.5 input pixels per source row. Sampling the centres of alternating
    # stripes yields 3/4, 3/4, 1/4, 1/4, not a uniform grey.
    source = np.zeros((1152,1536), np.uint8)
    source[::2] = 255
    Image.fromarray(source).save(root/'stripes.png')
    photo = run(root, 'photo', 'image', '--image', root/'stripes.png', '--exposure-ms', '10',
                '--decay-ms', '1')
    verify(photo)
    index = np.floor((np.arange(576)+.5)*256/576).astype(int)
    level = np.where(index % 4 < 2, .75, .25)
    expected = np.broadcast_to(255*level[:,None,None], (576,1248,3))
    np.testing.assert_allclose(read(photo)[1:-1,96:-96], expected[1:-1,96:-96], atol=1)
    # Independently integrate the last four scans of each row.
    screen = read(photo, 'crt')
    for y in (110, 264, 265, 417, 528):
        dose = 0.
        for j, weight in zip((y-1, y, y+1), (.15, .7, .15)):
            n = (335 if j%2 else 22)+j//2
            age = (625*H - n*H - 252 - 624)/24000 + 40*np.arange(4)
            dose += weight*level[j]**2.2*np.sum(np.exp(-np.maximum(0, age-10))-np.exp(-age))
        np.testing.assert_allclose(screen[y, 384], 255*dose**(1/2.2), atol=1.5)
    # Preview files must also be protected from aliases of the input.
    protected = root/'protected'
    protected.mkdir()
    alias = protected/'crt.png'
    alias.hardlink_to(root/'stripes.png')
    run_args = [exe, '--out', protected, '--pal03', 'image', '--image',
                root/'stripes.png', '--display']
    assert subprocess.run(run_args).returncode != 0
    assert (np.array(Image.open(alias)) == source).all()
    alias.unlink()
    (protected/'crt.rgb').hardlink_to(root/'stripes.png')
    assert subprocess.run([*run_args, '--crt-video']).returncode != 0
    assert (np.array(Image.open(root/'stripes.png')) == source).all()


with tempfile.TemporaryDirectory() as folder:
    check(Path(folder))
