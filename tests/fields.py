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
