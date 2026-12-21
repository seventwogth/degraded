"""Smoke-test the public media entry point and the C signal path together."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

exe = Path(sys.argv[1]).resolve()
script = Path(__file__).resolve().parents[1]/'app'/'render.py'


def render(source, dest, *args):
    subprocess.run([sys.executable, script, source, dest, '--exe', exe, *args], check=True)


def verify(path, n, fps):
    stream = json.loads(subprocess.check_output([
        'ffprobe', '-v', 'error', '-count_frames', '-show_streams', '-of', 'json', path
    ]))['streams'][0]
    assert (stream['width'], stream['height']) == (768, 576)
    assert int(stream['nb_read_frames']) == n and stream['avg_frame_rate'] == f'{fps}/1'


def check(root):
    raw = root/'scene.f32'
    rgb = np.full((4,24,32,3), .025, '<f4')
    rgb[0,8:16,6:10] = 8
    rgb[1,8:16,22:26] = 8
    rgb.tofile(raw)
    raw.with_suffix('.json').write_text(json.dumps(dict(width=32, height=24, fps=50, fields=4)))
    render(raw, root/'camera.mp4', '--keep', root/'recording', '--decay-ms', '32', '--chroma-2h',
           '--vhs-scar', '48.02', '5.05', '.06', '--tracking-um', '-2', '--vhs-save', root/'movie.dgv')
    verify(root/'camera.mp4', 4, 50)
    recorded = root/'recording'
    settings = json.loads((recorded/'take.json').read_text())
    assert settings['source_height'] == 256 and settings['chroma_2h']
    assert settings['vhs_scar'] == [48.02, 5.05, .06] and settings['tracking_um'] == -2
    traces = np.genfromtxt(recorded/'vhs.csv', delimiter=',', names=True)
    assert traces['comb_samples'].max() == 1248
    assert (traces['cross_um'] == -2).all() and traces['scar_length'].max() > 0
    render(root/'movie.dgv', root/'from-tape.png', '--keep', root/'replay',
           '--tracking-um', '-2', '--decay-ms', '32', '--chroma-2h')
    for name in ('playback.f32', 'crt.png', 'vhs.csv'):
        assert (recorded/name).read_bytes() == (root/'replay'/name).read_bytes()
    assert not (root/'replay'/'cvbs.f32').exists()
    assert 'tape_seed' not in json.loads((root/'replay'/'take.json').read_text())
    # Relocate the first frame one frame forward. The low carrier advances
    # by 45 degrees in 625 lines. A later erase must win on overlap.
    edited = root/'edited.dgv'
    edit = ['--vhs-write', str(root/'movie.dgv'), '0', '40', '40', '3',
            '--vhs-erase', '60', '4', '3']
    render(root/'movie.dgv', root/'edit.png', '--keep', root/'edit', *edit, '--vhs-save', edited)
    assert sum(json.loads((root/'edit'/'take.json').read_text())['vhs_edits'], []) == edit
    def tracks(path):
        data = path.read_bytes()
        assert data[:8] == b'DGVHS\0\1\0'
        return np.frombuffer(data[-4*480000*8:], '<i2').reshape(2, 960000, 4)
    old, new = tracks(root/'movie.dgv'), tracks(edited)
    np.testing.assert_array_equal(new[0], old[0])
    expected = old[0].copy()
    uv = old[0, :, 2:].astype(float)
    expected[:, 2:] = np.rint(uv @ np.array([[1, 1], [-1, 1]])/np.sqrt(2))
    expected[480000:576000] = 0
    np.testing.assert_array_equal(new[1], expected)
    assert (recorded/'playback.f32').stat().st_size == 4*480000*4
    frames = np.fromfile(recorded/'crt.rgb', np.uint8).reshape(4,576,768,3)
    np.testing.assert_array_equal(frames[-1], np.asarray(Image.open(recorded/'crt.png')))
    assert frames[0,220:330,150:230].mean() > frames[0,220:330,540:620].mean()+25
    assert frames[1,220:330,540:620].mean() > frames[0,220:330,540:620].mean()+25
    # Same camera exposure and signal, independent of tape and screen.
    render(raw, root/'direct.mp4', '--vhs', 'off', '--screen', 'direct', '--keep', root/'bypass')
    verify(root/'direct.mp4', 2, 25)
    # At 10 fps a single input spans more than a single 40 ms PAL frame.
    render(raw, root/'short.mp4', '--vhs', 'off', '--seconds', '.04', '--input-fps', '10')
    verify(root/'short.mp4', 2, 50)
    assert (recorded/'cvbs.f32').read_bytes() == (root/'bypass'/'cvbs.f32').read_bytes()
    assert not (root/'bypass'/'playback.f32').exists()
    assert not (root/'bypass'/'crt.rgb').exists()

    # The automatic take ID is sufficient to replay this preset, including
    # the camera, the tape map and the player. Zero is a valid override.
    opts = ['--degrade', '--vhs', 'worn', '--screen', 'direct']
    render(raw, root/'take.png', *opts, '--keep', root/'take')
    take = json.loads((root/'take'/'take.json').read_text())
    assert 0 <= take['seed'] == take['camera_seed'] < 2**32
    assert take['source_height'] == 256 and take['lag'] == .18
    assert take['sensor_noise'] == take['drift'] == 1 and take['dropouts'] > 0
    render(raw, root/'repeat.png', *opts, '--seed', str(take['seed']), '--keep', root/'repeat')
    for name in ('cvbs.f32', 'playback.f32', 'vhs.csv'):
        assert (root/'take'/name).read_bytes() == (root/'repeat'/name).read_bytes()
    assert (root/'take'/'cvbs.f32').read_bytes() != (recorded/'cvbs.f32').read_bytes()
    render(raw, root/'zero.png', '--degrade', '--seed', '1', '--source-height', '0',
           '--lag', '0', '--sensor-noise', '0', '--drift', '0', '--dropouts', '0', '--instability', '0',
           '--screen', 'direct', '--keep', root/'zero')
    render(raw, root/'native.png', '--source-height', '0', '--keep', root/'native')
    for name in ('cvbs.f32', 'playback.f32'):
        assert (root/'zero'/name).read_bytes() == (root/'native'/name).read_bytes()
    assert (root/'zero'/'cvbs.f32').read_bytes() != (recorded/'cvbs.f32').read_bytes()

    def random_take(name, *flags):
        render(raw, root/(name+'.png'), '--randomize', '--screen', 'direct',
               '--keep', root/name, *flags)
        return json.loads((root/name/'take.json').read_text())

    first = random_take('first', '--seed', '72')
    second = random_take('second', '--seed', '12')
    assert first['source_height'] == second['source_height'] == 256
    assert first['device_seed'] != second['device_seed'] and first['tape_seed'] != second['tape_seed']
    assert first['sensor_noise'] != second['sensor_noise'] and first['dropouts'] != second['dropouts']
    pinned = random_take('pinned', '--seed', '12', '--device-seed', str(first['device_seed']),
                         '--camera-seed', '72')
    assert pinned['dropouts'] == second['dropouts'] and pinned['tape_seed'] == second['tape_seed']
    assert (root/'pinned'/'cvbs.f32').read_bytes() == (root/'first'/'cvbs.f32').read_bytes()
    fixed = random_take('fixed', '--seed', 'random', '--source-height', '360',
                        '--sensor-noise', '0', '--vhs', 'off')
    assert fixed['source_height'] == 360 and fixed['sensor_noise'] == 0
    assert fixed['dropouts'] is None and 'tape_seed' not in fixed
    for flags in (['--degrade', '--camera', 'off'], ['--source-height', '-1'],
                  ['--vhs', 'off', '--dropouts', '0'], ['--seed', '4294967296']):
        assert subprocess.run([sys.executable, script, raw, root/'invalid.png', '--exe', exe, *flags],
                              stderr=subprocess.DEVNULL).returncode == 2
    render(root/'camera.mp4', root/'video.png', '--vhs', 'off')
    assert Image.open(root/'video.png').size == (768,576)
    render(root/'video.png', root/'photo.png', '--vhs', 'off', '--camera', 'off', '--seconds', '.04')
    assert Image.open(root/'photo.png').size == (768,576)
    # No FFmpeg spatial resize before the C sampler. Compare an odd-sized,
    # high-frequency image at the actual encoder output with both paths.
    photo = root/'fine.png'
    Image.fromarray(np.random.default_rng(9).integers(0,256,(801,1103,3),np.uint8)).save(photo)
    for name, camera, flags in [('points','off',[]), ('optics','lens',['--lens','--ccd-smear','.09'])]:
        render(photo, root/(name+'.png'), '--camera', camera, '--seconds', '.04', '--vhs', 'off',
               '--screen', 'direct', '--keep', root/name)
        ref = root/(name+'-reference')
        subprocess.run([exe,'--pal03','image','--image',photo,'--out',ref,*flags],check=True)
        actual = (root/name/'cvbs.f32').read_bytes()
        assert len(actual) == 625*1536*4
        assert actual == (ref/'cvbs.f32').read_bytes()[:len(actual)]
    # The lab4 tracer writes square interleaved float RGB files.
    rgb[0,:,:24].tofile(root/'square.rgb')
    render(root/'square.rgb', root/'lab.png', '--input-size', '24', '24', '--linear-rgb',
           '--screen', 'direct', '--vhs', 'off', '--seconds', '.04')
    lab = np.asarray(Image.open(root/'lab.png'))
    assert lab[220:320,300:360].mean() > lab[220:320,20:55].mean()+80


with tempfile.TemporaryDirectory() as tmp:
    check(Path(tmp))
