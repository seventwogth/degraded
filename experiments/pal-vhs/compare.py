"""Compare two PAL receivers and decks on exactly the same float32 CVBS."""
import argparse
import csv
import hashlib
import json
import platform
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

FS, H, W = 24_000_000, 1536, 1248
BANDS = ('black', 'white', 'stairs', 'bars', '2T', 'multiburst', 'grating', 'moving_edge')
TONES = (0.5, 1, 2, 3, 4, 5)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fixture(blank, frames):
    # Keep sync and burst from the first encoder. Insert analytic active
    # voltages directly so sensor scaling cannot soften a test stimulus.
    wire = np.fromfile(blank, '<f4')[:frames*625*H].reshape(-1,H).copy()
    j = np.arange(W)
    bars = np.array([[1,1,1],[1,1,0],[0,1,1],[0,1,0],[1,0,1],[1,0,0],[0,0,1],[0,0,0]])
    r,g,b = .75*bars[j//156].T
    y = .299*r+.587*g+.114*b
    freq = np.array(TONES)[j//208]*1e6
    for f in range(2*frames):
        start = f//2*625 + (335 if f%2 else 22)
        for row in range(288):
            i = start+row
            phase = 2*np.pi*((i*H+252+j)*709379 % 3840000)/3840000
            pattern = row//36
            if pattern == 0:
                v = np.zeros(W)
            elif pattern == 1:
                v = np.ones(W)
            elif pattern == 2:
                v = (j//104)/11
            elif pattern == 3:
                v = y+.493*(b-y)*np.sin(phase)+(-1)**i*.877*(r-y)*np.cos(phase)
            elif pattern == 4:
                # sin^2 pulse, 200 ns half-amplitude width at 5 MHz.
                v = np.cos(np.pi/2*np.clip((j-624)/4.8,-1,1))**2
            elif pattern == 5:
                v = .5+.35*np.sin(2*np.pi*freq*(j%208)/FS)
            elif pattern == 6:
                v = .5+.4*np.sin(2*np.pi*j/5.5)
            else:
                v = (j >= 440+24*f+row-252).astype(float)
            lo,hi = (768 if i%625 == 22 else 0), (480 if i%625 == 622 else W)
            wire[i,252+lo:252+hi] = .7*v[lo:hi]
    return wire


def transfer(x,y):
    # 36 rows per band. Exclude the first/last 4 lines and both ends.
    x,y = (np.asarray(a,dtype=float)[4:-4,64:-64] for a in (x,y))
    return dict(mean_V=float(y.mean()), rms_error_V=float(np.sqrt(np.mean((y-x)**2))))


def pulse(x,y):
    lag = int(np.argmax(y)-np.argmax(x))
    return dict(delay_samples=lag, gain=float(y.max()/x.max()))


def spectrum(x):
    win = np.hanning(x.shape[-1])
    return np.abs(np.fft.rfft((x-x.mean(axis=-1,keepdims=True))*win))*2/win.sum()


def self_test():
    ref = np.zeros(128)
    ref[17] = 1
    assert pulse(ref,.75*np.roll(ref,7)) == {'delay_samples':7,'gain':.75}
    a = np.zeros((36,W))
    assert transfer(a,a+.25)['rms_error_V'] == .25
    s = spectrum(.2*np.cos(2*np.pi*np.arange(W)*2e6/FS))
    assert s.argmax()*FS/W == 2e6 and abs(s.max()-.2)<1e-6


def plots(out, x, y, rgb):
    # One-sided amplitude spectrum of full active lines, averaged in power.
    canvas = Image.new('RGB',(960,370),'#101822')
    draw = ImageDraw.Draw(canvas)
    for k in range(0,13,2):
        a = 50+44*k
        draw.line((a,40,a,320),fill='#334155')
        draw.text((a-4,325),str(k),fill='white')
    for k in range(0,81,20):
        a = 40+3.5*k
        draw.line((50,a,578,a),fill='#334155')
        draw.text((20,a-5),str(-k),fill='white')
    draw.text((20,12),'dBV peak     direct / VHS     multiburst',fill='white')
    draw.text((542,344),'MHz',fill='white')
    values = []
    for signal,color in [(x,'#42e5cc'),(y,'#ffb057')]:
        amp = np.sqrt(np.mean(spectrum(signal)**2,axis=0))
        db = 20*np.log10(np.maximum(amp,1e-8))
        values.append(db)
        draw.line([(50+i*528/(len(db)-1),40-3.5*np.clip(v,-80,0))
                   for i,v in enumerate(db)], fill=color,width=2)
    np.savetxt(out/'spectrum.csv',np.column_stack((np.fft.rfftfreq(W,1/FS),*values)),
               delimiter=',',header='Hz,direct_dBV_peak,vhs_dBV_peak',comments='')
    draw.text((635,12),'U / V from decoded RGB8    +/-0.7',fill='white')
    draw.ellipse((640,40,920,320),outline='#475569')
    draw.line((640,180,920,180),fill='#64748b')
    draw.line((780,40,780,320),fill='#64748b')
    for data,color in zip(rgb,('#42e5cc','#ffb057')):
        r,g,b = data[112:140,::3].reshape(-1,3).astype(float).T/255
        luma = .299*r+.587*g+.114*b
        draw.point(list(zip(780+200*.493*(b-luma),180-200*.877*(r-luma))),fill=color)
    for x0,title,color in [(670,'Direct','#42e5cc'),(810,'VHS','#ffb057')]:
        draw.text((x0,339),title,fill=color)
    canvas.save(out/'instruments.png')


def compare_images(path, a, b):
    diff = np.abs(a.astype(np.int16)-b)
    Image.fromarray(np.minimum(255,4*diff).astype('uint8')).save(path)
    return dict(mae_codes=float(diff.mean()), max_codes=int(diff.max()))


def measure(exe, out, common, wire, options, revision):
    out.mkdir()
    logs = {}
    images = []
    for label, extra in [('direct',[]), ('vhs',options)]:
        target = out/label
        args = ['--pal03','replay','--input',str(common),'--seed','1','--block','257',*extra]
        proc = subprocess.run([exe,*args,'--out',target],check=True,stderr=subprocess.PIPE)
        logs[label] = dict(args=args, diagnostics=proc.stderr.decode(errors='replace'))
        with Image.open(target/'fields.png') as picture:
            images.append(np.array(picture))
        with (target/'lines.csv').open() as stream:
            rows = list(csv.DictReader(stream))
        logs[label]['active_lines'] = len(rows)
        logs[label]['color_lines'] = sum(r['state']=='color' for r in rows)
        expected = [frame+start+j for frame in range(0,len(wire),625)
                    for start in (22,335) for j in range(288)]
        if ([int(r['sample']) for r in rows] != [i*H for i in expected]
                or images[-1].shape!=(len(rows),W,3)):
            raise ValueError(f'{label}: incomplete raster, cannot align the two paths')
    playback = np.fromfile(out/'vhs/playback.f32','<f4').reshape(wire.shape)
    def active(sig):
        fields = [sig[n:n+288,252:1500] for frame in range(0,len(sig),625)
                  for n in (frame+22,frame+335)]
        return np.stack(fields).reshape(-1,8,36,W)
    a,b = active(wire),active(playback)
    metrics = []
    for field in range(len(a)):
        entry = {name:transfer(x,y) for name,x,y in zip(BANDS,a[field],b[field])}
        entry['2T'].update(pulse(a[field,4,18],b[field,4,18]))
        metrics.append(entry)
    plots(out, a[:,5,4:-4].reshape(-1,W), b[:,5,4:-4].reshape(-1,W), images)
    return dict(binary=str(exe), sha256=digest(exe), revision=revision, paths=logs,
                per_field=metrics, rgb=compare_images(out/'difference-x4.png',*images)), images


def run(args,out):
    self_test()
    a,b = args.first.resolve(),args.second.resolve()
    out.mkdir(parents=True,exist_ok=False)
    subprocess.run([a,'--pal03','black','--out',out/'sync'],check=True)
    wire = fixture(out/'sync/cvbs.f32',1 if args.check else 4)
    common = out/'input.f32'
    wire.tofile(common)
    settings = ['--vhs',args.profile,'--tape-seed','1','--dropouts',str(args.dropouts),
                '--tracking-um',str(args.tracking)]
    alternate = settings.copy()
    if args.tracking_b is not None:
        alternate[-1] = str(args.tracking_b)
    if args.truth:
        alternate.append('--vhs-truth')
    report = dict(schema=1, source='SIMULATED', input_sha256=digest(common),
                  sample_rate_Hz=FS, format='CVBS float32 LE V', samples_per_line=H,
                  first_field=1, receiver='fixed grid, sync 620 ohm / 510 pF, no hold',
                  channel='unloaded, noise/echo off', tape='no scar, no instability, 2H off',
                  bands=list(BANDS), tones_MHz=TONES, seed=1, python=platform.python_version(),
                  numpy=np.__version__, platform=platform.platform())
    first, left = measure(a,out/'A',common,wire,settings,args.rev_a)
    second, right = measure(b,out/'B',common,wire,alternate,args.rev_b)
    report.update(A=first,B=second)
    if digest(common)!=report['input_sha256']:
        raise ValueError('Input changed during measurement')
    report['between_versions'] = {}
    for name,x,y in zip(('direct','vhs'),left,right):
        report['between_versions'][name] = compare_images(out/f'{name}-x4.png',x,y)
    if first['sha256']==second['sha256'] and settings==alternate:
        for path in ('direct/fields.png','vhs/playback.f32','vhs/vhs.csv','vhs/lines.csv','vhs/fields.png'):
            if digest(out/'A'/path)!=digest(out/'B'/path):
                raise ValueError(f'Non-repeatable output: {path}')
    (out/'report.json').write_text(json.dumps(report,indent=2,allow_nan=False)+'\n',encoding='utf-8')
    print(out/'report.json', report['between_versions'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('first',type=Path)
    parser.add_argument('second',type=Path)
    parser.add_argument('output',type=Path,nargs='?')
    parser.add_argument('--profile',choices=['sp','worn','tracking'],default='sp')
    parser.add_argument('--tracking',type=float,default=0)
    parser.add_argument('--dropouts',type=float,default=0)
    varied = parser.add_mutually_exclusive_group()
    varied.add_argument('--tracking-b',type=float,help='change only deck B tracking, in um')
    varied.add_argument('--truth',action='store_true',help='apply diagnostic concealment only to B')
    parser.add_argument('--rev-a',default='unknown')
    parser.add_argument('--rev-b',default='unknown')
    parser.add_argument('--check',action='store_true')
    args = parser.parse_args()
    if args.truth and not args.dropouts:
        parser.error('Use --dropouts with --truth to supply a nonempty damage stimulus')
    if args.output:
        run(args,args.output.resolve())
    elif args.check:
        with tempfile.TemporaryDirectory() as tmp:
            run(args,Path(tmp)/'check')
    else:
        parser.error('Specify a new output directory')
