"""Render a PAL lock monitor from actual active-line telemetry and CRT RGB24."""
import argparse
import csv
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFont


LOOPS = ('h', 'v', 'c')
NAMES = ('Строка', 'Поле', 'Цвет')
STATES = ('Свободный ход', 'Подстройка', 'Захват')
COLORS = ('#ff8174', '#ffc067', '#58e1bf')
W, H = 384, 720
FRAME = 768*576*3


def measure(path):
    keys = ['sample', 'h_period', 'v_period', 'c_hz', 'saturation']
    keys += [k+'_'+suffix for suffix in ('locked','sync') for k in LOOPS]
    with path.open() as stream:
        data = np.array([[float(row[k]) for k in keys] for row in csv.DictReader(stream)])
    if not data.size or np.any(data[:,1:3] <= 0):
        raise ValueError('expected a nonempty three-loop lines.csv')
    times = data[:,0]/24000
    frequencies = data[:,1:4].copy()
    frequencies[:,:2] = 24e6/frequencies[:,:2]
    states = np.where(data[:,5:8], 2, data[:,8:11]).astype(int)
    changed = np.vstack((np.ones(3,bool),np.diff(states,axis=0)!=0))
    since = np.maximum.accumulate(np.where(changed,times[:,None],0),axis=0)
    return times, frequencies, states, data[:,4], since


def panel_writer(regular, bold, mono):
    fonts = {}
    def panel(data, ms, factor):
        times, freq, states, saturation, since = data
        im = Image.new('RGB', (W,H), '#101922')
        d = ImageDraw.Draw(im)
        def text(x,y,s,size=16,color='#edf4fa',face=regular,right=False):
            if (face,size) not in fonts:
                fonts[face,size] = ImageFont.truetype(face, size)
            d.text((x,y),s,fill=color,font=fonts[face,size],anchor='rt' if right else 'lt')
        grey = '#a2b7cb'
        text(26,27,'DEGRADED',18,COLORS[2],bold)
        text(358,28,'PAL   625 / 50',17,grey,mono,True)
        text(26,71,'Три петли ФАПЧ',30,face=bold)
        text(26,119,'Повтор  × 1/'+str(factor) if factor>1 else 'В реальном времени',
             17,COLORS[1] if factor>1 else grey)
        text(358,119,('%06.3f'%(ms/1000)).replace('.',',')+' с',18,face=mono,right=True)
        idx = np.searchsorted(times,ms,side='right')-1
        duration = 1600/factor
        history = np.searchsorted(times, np.linspace(ms-duration,ms,332), side='right')-1
        for k,label in enumerate(NAMES):
            top = 167+150*k
            d.line((26,top,358,top),'#30404d')
            text(26,top+22,label,22,face=bold)
            if idx < 0:
                continue
            state = states[idx,k]
            color = COLORS[state]
            text(358,top+25,STATES[state],18,color,bold,True)
            f = f'{freq[idx,k]:,.{3 if k==1 else 2}f}'.replace(',',' ').replace('.',',')
            text(26,top+64,f+' Гц',23,face=mono)
            stamp = ('%.2f'%since[idx,k]).replace('.',',')
            text(358,top+69,'с '+stamp+' мс',15,grey,mono,True)
            for x,i in enumerate(history):
                d.line((26+x,top+108,26+x,top+119),
                       COLORS[states[i,k]] if i>=0 else '#30404d')
        text(26,613,'−%d мс'%duration,15,grey,mono)
        text(358,613,'сейчас',15,grey,right=True)
        text(26,657,'Усиление цвета',17,grey)
        # Average over the displayed time slice, including the PAL burst
        # mask. The last line alone may have no burst on a locked field.
        first = np.searchsorted(times,ms-20/factor,side='right')
        gain = saturation[first:idx+1].mean() if first<=idx else 0
        text(358,657,f'{gain:.0%}',18,face=mono,right=True)
        d.rectangle((26,686,357,690),'#30404d')
        if gain>0:
            d.rectangle((26,686,26+round(331*gain),690),'#b4a0ff')
        return im
    return panel


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--credit',default='')
    p.add_argument('--fonts',nargs=3,default=['DejaVuSans.ttf','DejaVuSans-Bold.ttf','DejaVuSansMono.ttf'])
    p.add_argument('--replay',nargs=3,type=int,metavar=('FIRST_FIELD','FIELDS','FACTOR'))
    a = p.parse_args()
    data = measure(a.folder/'lines.csv')
    panel = panel_writer(*a.fonts)
    raw = a.folder/'crt.rgb'
    total,rest = divmod(raw.stat().st_size,FRAME)
    if not total or rest:
        p.error('incomplete CRT stream')
    timeline = [(0,total,1)]
    if a.replay:
        start,count,factor = a.replay
        if min(count,factor)<1 or start<0 or start+count>total:
            p.error('replay outside recording')
        timeline.append(a.replay)
    # Keep the measured CRT fields intact. FFmpeg scales the video and
    # attaches a separate instrument panel. Only the replay repeats fields.
    def video(size,source):
        return ['-f','rawvideo','-pixel_format','rgb24','-video_size',size,
                '-framerate','50','-i',source]
    graph = '[0:v]scale=960:720:flags=lanczos,setsar=1[p]'
    if a.replay:
        graph += (f';[p]split[main][r];[r]trim=start_frame={start}:end_frame={start+count},'
                  f'setpts={factor}*(PTS-STARTPTS),tpad=stop_mode=clone:stop={factor+1},'
                  f'fps=50,trim=end_frame={factor*count}[slow];'
                  '[main][slow]concat=n=2:v=1:a=0,settb=1/50,setpts=N[v]')
    graph += (';[v]' if a.replay else ';[p]')+'[1:v]hstack,format=yuv420p[out]'
    frames = sum(n*f for _,n,f in timeline)
    cmd = [a.ffmpeg,'-v','error','-nostdin','-n',*video('768x576',raw),*video(f'{W}x{H}','pipe:0'),
           '-filter_complex',graph,'-map','[out]','-an','-frames:v',str(frames),'-r','50',
           '-c:v','libx264','-threads','5','-preset','veryfast','-crf','15','-movflags','+faststart',
           '-metadata','comment='+a.credit,a.output]
    with subprocess.Popen(cmd,stdin=subprocess.PIPE) as proc:
        for first,n,factor in timeline:
            for i in range(n*factor):
                ms = (first+(i+1)/factor)*20
                proc.stdin.write(panel(data,ms,factor).tobytes())
    if proc.returncode:
        raise SystemExit(proc.returncode)


if __name__=='__main__':
    main()
