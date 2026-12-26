"""Compare the received H clock against two aligned PAL transmitters.

Input thumbnails are optional 768x576 RGB24, 25p, starting at each source's
first frame. They are used only for presentation, never for classification.
"""
import argparse
import csv
from pathlib import Path
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFont


W, H = 384, 720
A, B = '#48dfc2', '#ffac6e'
TEXT, GREY, GRID = '#f2f6fa', '#a2b7c9', '#304153'
STATES = ('Нет захвата', 'Источник A', 'Источник B', 'Неоднозначно')
COLORS = ('#ff7d88', A, B, GREY)


def measurements(path, frames):
    keys = 'sample mix_b a_edge b_edge h_locked h_sync v_locked c_locked'.split()
    with path.open() as stream:
        rows = np.array([[float(row[k]) for k in keys] for row in csv.DictReader(stream)])
    # One comparison per 20 ms screen exposure step. Require both lock and
    # recent measured sync. A coasting oscillator alone is not evidence.
    edges = np.searchsorted(rows[:,0], np.arange(frames+1)*480000)
    result = []
    for i,(first,end) in enumerate(zip(edges,edges[1:])):
        part = rows[first:end]
        if not len(part):
            result.append((20*(i+1),np.nan,np.nan,np.nan,0,0,0))
            continue
        error = np.median(np.abs(part[:,2:4]),axis=0)
        state = 0
        if len(part)>=32 and np.mean(part[:,4]*part[:,5])>=.6:
            state = int(error[0]<=8)+2*int(error[1]<=8)
        result.append((20*(i+1),part[:,1].mean(),*error/24,state,
                       *np.mean(part[:,6:8],axis=0)))
    return np.array(result)


def draw_panel(data, frame, fonts, previews):
    ms,gain,ea,eb,state,v,c = data[frame]
    state = int(state)
    im = Image.new('RGB',(W,H),'#101923')
    d = ImageDraw.Draw(im)
    def label(x,y,value,size=16,color=TEXT,style=0,right=False):
        d.text((x,y),value,fill=color,font=fonts[style,size],anchor='rt' if right else 'lt')
    label(24,24,'DEGRADED',17,A,1)
    label(360,26,f'{ms/1000:05.2f} с'.replace('.',','),17,GREY,2,True)
    label(24,63,'Микшер PAL',28,TEXT,1)
    for j,(code,color) in enumerate([('A',A),('B',B)]):
        x=24+176*j
        label(x,117,'ВХОД '+code,16,color,1)
        value=gain if j else 1-gain
        label(x+160,117,'—' if np.isnan(value) else f'{value:.0%}',18,color,2,True)
        if previews:
            d.rectangle((x-2,143,x+161,266),outline=color if state==j+1 else GRID,width=2)
        else:
            label(x+80,180,code,48,color,1)
    d.rectangle((24,285,359,294),GRID)
    if np.isfinite(gain):
        width=round(336*(1-gain))
        if width: d.rectangle((24,285,23+width,294),A)
        if width<336: d.rectangle((24+width,285,359,294),B)
    label(24,326,'СТРОЧНАЯ СИНХРОНИЗАЦИЯ',15,GREY,1)
    label(24,358,STATES[state],27,COLORS[state],1)
    label(24,413,'Расхождение с импульсом',16,GREY)
    for j,(code,color,e) in enumerate([('A',A,ea),('B',B,eb)]):
        x=24+j*176
        label(x,445,code,17,color,1)
        label(x+160,445,'—' if np.isnan(e) else f'{e:.2f} мкс'.replace('.',','),17,color,2,True)
    # The same time axis runs through the full take. Break at missing lines.
    for y in (485,526,567):
        d.line((24,y,359,y),GRID)
    for j,color in enumerate((A,B)):
        last=None
        for k,value in enumerate(data[:frame+1,j+2]):
            if np.isnan(value):
                last=None
                continue
            point=(24+round(335*k/max(1,len(data)-1)),567-round(82*value/32))
            if last is not None:
                d.line([last,point],color,width=2)
            last=point
        if last:
            x,y=last
            d.ellipse((x-3,y-3,x+3,y+3),fill=color)
    label(24,582,'0 с',14,GREY,2)
    label(360,582,f'{data[-1,0]/1000:g} с',14,GREY,2,True)
    for j,(name,lock) in enumerate([('Поле',v),('Цвет',c)]):
        y=621+40*j
        label(24,y,name,17)
        label(360,y,'Захват' if lock>=.6 else 'Поиск',17,A if lock>=.6 else GREY,1,True)
    return im


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--previews',nargs=2,type=Path,metavar=('A.rgb','B.rgb'))
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--fonts',nargs=3,default=['DejaVuSans.ttf','DejaVuSans-Bold.ttf','DejaVuSansMono.ttf'])
    p.add_argument('--credit',default='')
    p.add_argument('--report',type=Path)
    a=p.parse_args()
    raw=a.folder/'crt.rgb'
    frames,rest=divmod(raw.stat().st_size,768*576*3)
    if not frames or rest:
        p.error('expected complete CRT fields')
    data=measurements(a.folder/'lines.csv',frames)
    if a.report:
        with a.report.open('x',newline='') as out:
            w=csv.writer(out)
            w.writerow(['end_ms','b_gain','a_error_us','b_error_us','h_source','v_locked_fraction','c_locked_fraction'])
            for ms,gain,ea,eb,state,v,c in data:
                w.writerow([int(ms),gain,ea,eb,('unknown','A','B','ambiguous')[int(state)],v,c])
    fonts={(i,size):ImageFont.truetype(path,size) for i,path in enumerate(a.fonts)
           for size in (14,15,16,17,18,27,28,48)}
    def source(size,fps,path):
        return ['-f','rawvideo','-pixel_format','rgb24','-video_size',size,'-framerate',str(fps),'-i',path]
    cmd=[a.ffmpeg,'-v','error','-nostdin','-n',*source('768x576',50,raw),*source(f'{W}x{H}',50,'pipe:0')]
    graph='[0:v]scale=960:720:flags=lanczos,setsar=1[screen];[screen][1:v]hstack[base]'
    video='base'
    if a.previews:
        for j,path in enumerate(a.previews):
            cmd.extend(source('768x576',25,path))
            graph+=f';[{j+2}:v]scale=160:120:flags=area[thumb{j}];[{video}][thumb{j}]overlay={984+j*176}:145[v{j}]'
            video=f'v{j}'
    cmd+=['-filter_complex',graph,'-map',f'[{video}]','-an','-frames:v',str(frames),'-c:v','libx264',
          '-threads','5','-preset','veryfast','-crf','15','-pix_fmt','yuv420p','-movflags','+faststart',
          '-metadata','comment='+a.credit,a.output]
    with subprocess.Popen(cmd,stdin=subprocess.PIPE) as proc:
        for i in range(frames):
            proc.stdin.write(draw_panel(data,i,fonts,a.previews).tobytes())
    if proc.returncode:
        raise SystemExit(proc.returncode)


if __name__=='__main__':
    main()
