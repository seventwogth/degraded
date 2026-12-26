"""Check real frame order, sensor memory, PAL edges and contact-dependent noise."""
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image


exe = Path(sys.argv[1]).resolve()


def check(root):
    raw = root/'frames.rgb'

    def run(name, *args):
        out = root/name
        subprocess.run([exe, '--pal03', 'video', '--input', raw, '--out', out, *args], check=True)
        with Image.open(out/'fields.png') as picture:
            return np.asarray(picture).astype(float).reshape(-1, 2, 288, 1248, 3)

    grey = np.full((576, 768, 3), 128, np.uint8)
    grey.tofile(raw)
    flat = run('flat')[0,:,1:-1]
    edges = np.concatenate((flat[:,:,:24],flat[:,:,-24:]), axis=2)
    assert np.sqrt(np.mean((edges-128)**2)) < 1.5
    tracking = run('tracking', '--vhs', 'tracking').reshape(576,1248,3)
    with (root/'tracking'/'vhs.csv').open() as f:
        lines = list(csv.DictReader(f))
    good = np.array([r['switching']=='0' and r['drop_length']=='0' for r in lines])
    contact = np.array([float(r['contact']) for r in lines])
    scatter = tracking[:,64:-64].std(axis=1).mean(axis=1)
    strong = good & (contact>.6)
    weak = good & (contact<.1)
    assert strong.sum()>30 and weak.sum()>30
    assert np.median(scatter[weak]) > 4*np.median(scatter[strong])

    # The same grey returns after a dark shot. Exposure settles gradually.
    frames = np.stack([grey, grey, grey, grey, grey, grey])
    frames[:2] = 16
    frames[0,200:230,100:120] = 255
    frames[1,200:230,420:440] = 255
    frames.tofile(raw)
    direct = run('direct')
    np.testing.assert_allclose(direct[:, :, 80, 600, 0], frames[:,0,0,0,None].repeat(2,axis=1), atol=1)
    with (root/'direct'/'lines.csv').open() as f:
        fields = [int(r['field']) for r in csv.DictReader(f)]
    assert fields == [i%8+1 for i in range(12) for _ in range(288)]
    camera = run('camera', '--camcorder', '--ccd-smear', '.1')
    for i, (spot, dark) in enumerate(((179,699),(699,179))):
        # Far above the light, the smear follows its new column in both fields.
        assert (camera[i,:,33,spot,0] > camera[i,:,33,dark,0]+25).all()
    assert (np.diff(camera[2:,:,80,600,0],axis=0)<0).all()

    # These two sites see the same average light: two equal areas at
    # black and white, or a uniform code near 255 * (1/2) ** (1/2.2).
    # Include a dark reference so that metering cannot mask a gamma error.
    native = np.full((1152, 1536, 3), 32, np.uint8)
    native[288:864, 192:576] = 0
    native[288:864:2, 192:576] = 255
    native[288:864, 960:1344] = round(255 * .5**(1/2.2))
    native.tofile(raw)
    sensor = run('sensor', '--camcorder', '--input-size', '1536', '1152')[0]
    left = sensor[:, 130:150, 300:320].mean()
    right = sensor[:, 130:150, 924:944].mean()
    assert abs(left-right) < 1 and left > sensor[:, 130:150, 620:630].mean()+100
    # Averaging the very same pairs in code space before exposure loses light.
    native.reshape(576,2,768,2,3).mean(axis=(1,3)).round().astype(np.uint8).tofile(raw)
    late = run('late', '--camcorder')[0]
    assert late[:, 130:150, 300:320].mean()+30 < late[:, 130:150, 924:944].mean()

    # Non-integer aperture widths, moving highlights and both crop axes.
    clip = np.zeros((2, 720, 960, 3), np.uint8)
    clip[0, 220:260, 140:160] = 255
    clip[1, 220:260, 600:620] = 255
    flags = ['--camcorder', '--ccd-smear', '.1']
    clip.tofile(raw)
    base = run('native', *flags, '--input-size', '960', '720')
    for name, dx, dy in [('wide',160,0), ('tall',0,120)]:
        padded = np.pad(clip, ((0,0),(dy,dy),(dx,dx),(0,0)), constant_values=255)
        padded.tofile(raw)
        run(name, *flags, '--input-size', str(960+2*dx), str(720+2*dy))
        assert (root/name/'cvbs.f32').read_bytes() == (root/'native'/'cvbs.f32').read_bytes()
    # PNG and the first video frame use identical camera and PAL phase.
    Image.fromarray(clip[0]).save(root/'source.png')
    subprocess.run([exe, '--pal03', 'image', '--image', root/'source.png', *flags,
                    '--out', root/'photo'], check=True)
    with Image.open(root/'photo'/'fields.png') as picture:
        np.testing.assert_array_equal(np.asarray(picture)[:576], base[0].reshape(576,1248,3))

    # An emitter changes every 10 ms. No tone curve or clipping on input.
    # The two 20 ms fields integrate disjoint pairs of samples. A 10 ms
    # shutter sees only the first half of each pair at half the exposure.
    optics = ['--lens', '--input-size', '32', '24', '--linear-rgb', '--gain', '1']
    def flash(levels, fps, shutter, name, *args):
        a = np.broadcast_to(np.array(levels, dtype='<f4')[:,None,None,None],
                            (len(levels), 24, 32, 3))
        a.tofile(raw)
        image = run(name, *optics, '--input-fps', str(fps), '--shutter-ms', str(shutter), *args)
        return (image[:, :, 140:146, 610:630].mean(axis=(2,3,4))/255)**2.2

    levels = [.08, .32, .60, .40]
    np.testing.assert_allclose(flash(levels,100,20,'full'), [[.20,.50]], atol=.006)
    np.testing.assert_allclose(flash(levels,100,10,'short'), [[.04,.30]], atol=.006)
    np.testing.assert_allclose(flash([.12,.36,.48],75,20,'overlap'),
                               [[.20,.44]], atol=.006)
    # 4x reference white remains 4x brighter with a short exposure.
    np.testing.assert_allclose(flash([1.,4.],50,2,'hdr'), [[.1,.4]], atol=.006)
    np.testing.assert_allclose(flash([1.,4.],50,2,'filtered','--source-height','12'),
                               [[.1,.4]], atol=.006)
    np.testing.assert_allclose(flash([.5,0,0,0],50,20,'lag','--lag','.5'),
                               [[.5,.25],[.125,.0625]], atol=.006)

    # Repeated exposures of the same scene have different noise. Neither
    # changing the player nor reading a different block size changes the shot.
    np.full((2,24,32,3),.1,dtype='<f4').tofile(raw)
    shot = [*optics, '--sensor-noise', '1', '--drift', '1']
    noisy = run('noisy', *shot, '--camera-seed', '0')
    assert np.std(noisy[0,0]-noisy[1,0]) > 1
    run('repeat', *shot, '--seed', '0', '--block', '31', '--source-height', '256')
    run('new-shot', *shot, '--camera-seed', '1')
    run('new-device', *shot, '--camera-seed', '0', '--device-seed', '2')
    signal = (root/'noisy'/'cvbs.f32').read_bytes()
    assert signal == (root/'repeat'/'cvbs.f32').read_bytes()
    for other in ('new-shot','new-device'):
        assert signal != (root/other/'cvbs.f32').read_bytes()

    # At 50p the second field sees a different scene. Detail must use
    # uncorrected neighbours from its own exposure, even at the field ends.
    steps = np.full((2,576,768,3), 48, np.uint8)
    steps[0,:,384:] = 200
    steps[1,288:] = 200
    steps.tofile(raw)
    lens = ['--lens', '--source-height','0', '--gain','1', '--input-fps','50']
    plain = run('detail-base', *lens)[0]
    run('detail-zero', *lens, '--detail-h','0', '--detail-v','0', '--detail-radius','9')
    assert (root/'detail-base'/'cvbs.f32').read_bytes() == (root/'detail-zero'/'cvbs.f32').read_bytes()
    h = run('detail-h', *lens, '--detail-h','.45')[0]
    v = run('detail-v', *lens, '--detail-v','.22')[0]
    both = run('detail-both', *lens, '--detail-h','.45', '--detail-v','.22', '--detail-radius','5')[0]
    # Even an axis-aligned step has some shading from the lens. Change
    # only the other exposure instead of assuming zero orthogonal detail.
    def repeated(index):
        np.repeat(steps[index:index+1], 2, axis=0).tofile(raw)
        return run(f'detail-repeat-{index}', *lens, '--detail-h','.45', '--detail-v','.22')[0,index]
    np.testing.assert_array_equal(both[0], repeated(0))
    np.testing.assert_array_equal(both[1], repeated(1))
    steps.tofile(raw)
    dh = (h-plain)[0,140:146,610:638].mean(axis=(0,2))
    dv = (v-plain)[1,140:148,600:640].mean(axis=(1,2))
    assert dh.min() < -8 and dh.max() > 8 and dv.min() < -3 and dv.max() > 3
    wide = run('detail-wide', *lens, '--detail-h','.45', '--detail-radius','10')[0]
    assert not np.array_equal(wide[0], h[0])

    # Projected light goes straight from a renderer to the sensor optics.
    # Two identical white patches diverge only above reference white.
    lamps = np.full((2,24,32,3), .01, dtype='<f4')
    lamps[:,10:14,7:10] = 1
    lamps[:,10:14,22:25] = 1
    lamps[1,10:14,22:25] = 8
    projected = [*optics, '--projected', '--input-fps', '50', '--ccd-smear', '.002']
    lamps.tofile(raw)
    full = run('projected', *projected)[0]
    np.minimum(lamps,1).tofile(raw)
    clipped = run('projected-control', *projected)[0]
    np.testing.assert_array_equal(full[0], clipped[0])
    # A brighter lamp in field two affects even dark rows in its column.
    assert full[1,40,915].mean() > clipped[1,40,915].mean()+20
    np.testing.assert_array_equal(full[1,40,330], clipped[1,40,330])
    for value in [float('nan'), float('inf'), -1.]:
        np.full((24,32,3),value,dtype='<f4').tofile(raw)
        bad = subprocess.run([exe,'--pal03','video','--input',raw,*optics,'--out',root/'invalid'],
                             stderr=subprocess.DEVNULL)
        assert bad.returncode == 1 and not (root/'invalid').exists()

    # An off-camera lamp contributes only if light goes through the lens.
    panel = np.zeros((720,1280,3), np.uint8)
    panel[300:420,124:148] = 255
    panel.tofile(raw)
    size = ['--input-size', '1280', '720']
    before = run('cropped', '--camcorder', *size)
    after = run('outside', '--lens', *size)
    assert before[0,:,140:146,6:16].mean() < 2
    assert after[0,:,140:146,6:16].mean() > 15
    assert after[0,:,140:146,600:610].mean() < 2
    Image.fromarray(panel).save(root/'panel.png')
    subprocess.run([exe,'--pal03','image','--image',root/'panel.png','--lens',
                    '--out',root/'optical-photo'], check=True)
    with Image.open(root/'optical-photo'/'fields.png') as picture:
        np.testing.assert_array_equal(np.asarray(picture)[:576],after[0].reshape(576,1248,3))
    # Static PNGs also run the readout once for each field.
    opts = ['--lens','--sensor-noise','1','--drift','1','--source-height','360',
            '--detail-h','.45','--detail-v','.22']
    subprocess.run([exe,'--pal03','image','--image',root/'panel.png',*opts,
                    '--out',root/'noisy-photo'], check=True)
    with Image.open(root/'noisy-photo'/'fields.png') as picture:
        fields = np.asarray(picture)
        assert not np.array_equal(fields[:576], fields[576:1152])
        np.testing.assert_array_equal(fields[:576],run('still', *opts, *size)[0].reshape(576,1248,3))

    depth, track = root/'planes.d16', root/'focus.txt'
    stripes = np.zeros((2,576,768,3), np.uint8)
    stripes.reshape(2,576,32,24,3)[:,:,:,:12] = 210
    stripes.tofile(raw)
    planes = np.zeros(stripes.shape[:3], dtype='<u2')
    planes[0,:,:384] = 65535
    planes.tofile(depth)
    track.write_text('.1\n12\n')
    rack = run('rack', '--lens', '--depth', depth, '--focus-track', track, '--gain', '1')
    # Frame 0 focuses the left half. In frame 1 the entire scene is far.
    contrast = rack[:,:,:,120:500].std(axis=(2,3,4))
    right = rack[:,:,:,700:1100].std(axis=(2,3,4))
    assert (contrast[0] > 1.6*right[0]).all()
    assert (right[1] > 1.6*right[0]).all() and (contrast[1] > 1.6*right[0]).all()
    track.write_text('.1\nnan\n')
    result = subprocess.run([exe,'--pal03','video','--input',raw,'--out',root/'badtrack',
                             '--lens','--depth',depth,'--focus-track',track], capture_output=True)
    assert result.returncode and b'Invalid focus' in result.stderr

    grey.tofile(raw)
    for opts in (['--depth',depth], ['--lens','--depth',depth], ['--lens','--focus-track',track],
                 ['--lens','--depth',depth,'--source-height','256'],
                 ['--lens','--depth',depth,'--focus-m','3','--focus-track',track],
                 ['--lens','--depth',depth,'--depth-near-m','2','--depth-far-m','1'],
                 ['--input-size', '768', '0'], ['--camcorder', '--focus-m', '2'],
                 ['--lens','--source-height','577'], ['--lens','--drift','nan'],
                 ['--lens','--sensor-noise','-1'], ['--lens','--lag','1'],
                 ['--detail-h','.5'], ['--lens','--detail-h','nan'], ['--lens','--detail-v','1.1'],
                 ['--lens','--detail-radius','0'], ['--lens','--detail-radius','13'],
                 ['--camera-seed','0'], ['--device-seed','1'], ['--source-height','360'],
                 ['--projected'], ['--lens','--projected'],
                 ['--lens','--linear-rgb','--projected','--focus-m','3'],
                 ['--shutter-ms', '21', '--lens'], ['--lens','--f-number','0'],
                 ['--lens','--input-fps','0'], ['--linear-rgb','--camcorder'],
                 ['--lens','--focus-m','0'], ['--lens','--input-fps','50'], ['--camcorder', '--input-size', '768', '0'],
                 ['--camcorder', '--input-size', '4294967295', '4294967295'],
                 ['--camcorder', '--input-size', '1280', '720'], ['--camcorder', '--input-size', '768']):
        result = subprocess.run([exe,'--pal03','video','--input',raw,'--out',root/'invalid',*opts],
                                stderr=subprocess.DEVNULL)
        assert result.returncode in (1, 2) and not (root/'invalid').exists()

    raw.write_bytes(b'incomplete')
    for opts in (['--pal03','video','--input',raw], ['--pal03','video'],
                 ['--pal03','black','--camcorder'], ['--pal03','video','--input',raw,'--ccd-smear','.2']):
        result = subprocess.run([exe,*opts,'--out',root/'invalid'],stderr=subprocess.DEVNULL)
        assert result.returncode != 0 and not (root/'invalid').exists()


with tempfile.TemporaryDirectory() as folder:
    check(Path(folder))
