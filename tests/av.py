"""Exercise timing, feedback, the sound path, and interrupted field streams."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

exe = Path(sys.argv[1]).resolve()
app = Path(__file__).resolve().parents[1]/'app'


def streams(path):
    return json.loads(subprocess.check_output(['ffprobe', '-v', 'error', '-show_streams',
                                               '-of', 'json', path]))['streams']


def check(root):
    source = root/'source.mkv'
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=s=96x72:r=25',
                    '-f', 'lavfi', '-i', 'aevalsrc=0.2*sin(2*PI*500*t)|0.2*sin(2*PI*900*t):s=44100',
                    '-t', '1', '-c:v', 'ffv1', '-c:a', 'pcm_s16le', source], check=True)

    def render(name, *args):
        subprocess.run([sys.executable, app/'render.py', source, root/name, '--exe', exe,
                        '--start', '.24', '--keep', root/Path(name).stem, *args], check=True)
        return root/name

    control = ['--vhs', 'off', '--seconds', '.12']
    clean = render('clean.mp4', *control)
    v, a = streams(clean)
    assert a['codec_name'] == 'aac' and a['channels'] == 2 and a['sample_rate'] == '48000'
    assert float(v['duration']) == float(a['duration']) == .12
    audio = np.frombuffer(subprocess.check_output(['ffmpeg', '-v', 'error', '-i', clean, '-map',
                                                   '0:a', '-f', 'f32le', '-']), '<f4').reshape(-1,2)
    peaks = np.abs(np.fft.rfft(audio[:4800], axis=0)).argmax(axis=0)*10
    np.testing.assert_array_equal(peaks, [500,900])
    bypass = render('zero.png', *control, '--feedback', '0')
    assert (root/'zero/crt.rgb').read_bytes() == (root/'clean/crt.rgb').read_bytes()
    buf = np.fromfile(root/'clean/crt.rgb', 'u1').reshape(-1,576,768,3)
    np.testing.assert_array_equal(buf[-1], np.asarray(Image.open(bypass)))
    muted = render('loop.mp4', *control, '--feedback', '1.1', '--zoom', '.87',
                   '--rotation', '8', '--sound', 'mute')
    assert len(streams(muted)) == 1
    loop = np.fromfile(root/'loop/crt.rgb', 'u1').reshape(buf.shape)
    np.testing.assert_array_equal(loop[:2], buf[:2])
    assert not np.array_equal(loop[2], buf[2])
    _, direct = streams(render('direct.mp4', *control, '--screen', 'direct'))
    assert float(direct['duration']) == .12
    movie = render('show.mp4', '--showcase', '--seconds', '.72', '--seed', '72')
    v, a = streams(movie)
    assert float(v['duration']) == float(a['duration']) == .72 and int(v['nb_frames']) == 36
    data = np.genfromtxt(root/'show/light.csv', delimiter=',', names=True)
    assert set(data['view']) == set(range(5)) and data['gain'].max() > 1
    assert len(data) == 36 and np.isfinite(data['light']).all()
    # Two separate takes feed the very same CRT and sensor. Replaying a
    # truncated packet must fail rather than silently shortening the video.
    raster = root/'loop/take.raster'
    cut = root/'broken.raster'
    cut.write_bytes(raster.read_bytes()[:-1])
    for name, stream, ok in [('pair',raster,True), ('cut',cut,False)]:
        rgb = root/(name+'.rgb')
        result = subprocess.run([exe.with_name('degraded_monitor'), rgb, root/(name+'.csv'),
                                 '40', '1', '2', raster, stream], input=b'1 1.1 .87 8 0 0\n')
        assert (result.returncode == 0) == ok
        if ok:
            first, second = np.fromfile(rgb,'u1').reshape(2,*buf.shape)
            np.testing.assert_array_equal(first, loop)
            assert not np.array_equal(second[0], first[0])


with tempfile.TemporaryDirectory() as tmp:
    check(Path(tmp))
