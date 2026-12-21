#include "degraded/scan.h"

#include <math.h>
#include <stdlib.h>

static const double tau=6.28318530717958647693;
enum { HOP=4, SYNC_WINDOW=81, MAX_WINDOW=145, MAX_ROWS=256 };

// All segment durations in ns. Accumulate before rounding to the audio grid.
typedef struct {
    unsigned w,h,channels;
    unsigned header,sync,porch,pixel,gap,tail;
} raster;

static const raster gray={160,120,1,100000000,10000000,4000000,1000000,2000000,110000000};
static const raster m1={320,256,3,910000000,4862000,572000,457600,572000,0};

static const raster *profile(dg_scan_mode mode) {
    return mode==DG_SCAN_GRAY ? &gray : mode==DG_SCAN_M1 ? &m1 : NULL;
}

static unsigned period(const raster *p) {
    return p->sync+p->porch+p->channels*(p->w*p->pixel+p->gap);
}

static size_t rounded_sample(uint64_t ns) {
    return (size_t)((ns*DG_SCAN_RATE+500000000)/1000000000);
}

dg_scan_format dg_scan_get_format(dg_scan_mode mode) {
    const raster *p=profile(mode);
    if (!p) return (dg_scan_format){0};
    uint64_t ns=p->header+(uint64_t)p->h*period(p)+p->tail;
    return (dg_scan_format){p->w,p->h,rounded_sample(ns)};
}

typedef struct {
    double *audio;
    double phase;
    uint64_t ns;
    size_t pos;
} oscillator;

static void tone(oscillator *o,double hz,unsigned ns) {
    o->ns+=ns;
    size_t end=rounded_sample(o->ns);
    double step=tau*hz/DG_SCAN_RATE;
    while (o->pos<end) {
        o->audio[o->pos++]=.6*sin(o->phase);
        o->phase+=step;
        if (o->phase>=tau) o->phase-=tau;
    }
}

// Start, 44 LSB first, even parity, stop. The stop runs into the first sync.
static const unsigned vis[]={1200,1300,1300,1100,1100,1300,1100,1300,1100,1200};
static const unsigned gbr[]={1,2,0};

bool dg_scan_encode(dg_scan_mode mode,const uint8_t *rgb,double *audio) {
    const raster *p=profile(mode);
    if (!p || !rgb || !audio) return false;
    oscillator o={.audio=audio};
    if (p==&m1) {
        tone(&o,1900,300000000);
        tone(&o,1200,10000000);
        tone(&o,1900,300000000);
        for (unsigned i=0;i<10;i++) tone(&o,vis[i],30000000);
    } else tone(&o,1900,p->header);
    for (unsigned y=0;y<p->h;y++) {
        tone(&o,1200,p->sync);
        tone(&o,1500,p->porch);
        for (unsigned c=0;c<p->channels;c++) {
            for (unsigned x=0;x<p->w;x++) {
                const uint8_t *v=rgb+3*(y*p->w+x);
                double level=p==&m1 ? v[gbr[c]] : .299*v[0]+.587*v[1]+.114*v[2];
                tone(&o,1500+800*level/255,p->pixel);
            }
            tone(&o,1500,p->gap);
        }
    }
    if (p==&gray) {
        tone(&o,1200,p->sync);
        tone(&o,1500,p->tail-p->sync);
    }
    return o.pos==dg_scan_get_format(mode).samples;
}

typedef struct { double hz,amplitude; } point;

typedef struct {
    point *v;
    size_t n;
    double gate;
} track;

// A symmetric Blackman window around each quadrature sample. The local
// oscillator restarts at every centre, so the phase difference includes
// the carrier. v[k] is centred at audio sample k*HOP - HOP/2.
static bool demodulate(track *t,const double *audio,size_t count,unsigned window) {
    double peak=0;
    for (size_t i=0;i<count;i++) {
        if (!isfinite(audio[i])) return false;
        peak=fmax(peak,fabs(audio[i]));
    }
    if (!peak || count<window+HOP) return false;
    double re[MAX_WINDOW],im[MAX_WINDOW];
    int radius=(int)window/2;
    for (int i=-radius;i<=radius;i++) {
        double a=tau*i/(window-1);
        double weight=.42+.5*cos(a)+.08*cos(2*a);
        double phase=tau*1900*i/DG_SCAN_RATE;
        re[i+radius]=weight*cos(phase);
        im[i+radius]=-weight*sin(phase);
    }
    t->n=count/HOP;
    t->v=calloc(t->n,sizeof(*t->v));
    if (!t->v) return false;
    double last_i=0,last_q=0,max_amp=0;
    for (size_t k=(radius+HOP-1)/HOP;k<t->n;k++) {
        double a=0,b=0;
        const double *s=audio+k*HOP-radius;
        // Shorten the last window if the file ends at the final M1 separator.
        size_t left=count-k*HOP+radius;
        unsigned taps=left<window ? (unsigned)left : window;
        for (unsigned j=0;j<taps;j++) {
            double x=s[j]/peak;
            a+=x*re[j];
            b+=x*im[j];
        }
        double hz=atan2(b*last_i-a*last_q,a*last_i+b*last_q)*DG_SCAN_RATE/(tau*HOP);
        double amp=hypot(a,b);
        t->v[k]=(point){hz,amp};
        max_amp=fmax(max_amp,amp);
        last_i=a;
        last_q=b;
    }
    t->gate=.08*max_amp;
    return true;
}

static double at(const track *t,double sample) {
    double pos=sample/HOP+.5;
    if (pos<0 || pos>=t->n-1) return 0;
    size_t k=(size_t)pos;
    point a=t->v[k],b=t->v[k+1];
    if (a.amplitude<=t->gate || b.amplitude<=t->gate) return 0;
    return a.hz+(b.hz-a.hz)*(pos-k);
}

static bool low(const track *t,size_t k) {
    point p=t->v[k];
    return p.amplitude>t->gate && p.hz>1000 && p.hz<1380;
}

static bool header(const track *t,const raster *p,double end,double scale) {
    // Times relative to the end of the first line sync, in received samples/ms.
    double ms=scale*(DG_SCAN_RATE/1000);
    if (p==&gray) {
        for (int j=0;j<4;j++)
            if (fabs(at(t,end-(25+20*j)*ms)*scale-1900)>65) return false;
        return true;
    }
    double start=end-304.862*ms;
    for (int j=0;j<10;j++)
        if (fabs(at(t,start+(15+30*j)*ms)*scale-vis[j])>45) return false;
    return fabs(at(t,start-150*ms)*scale-1900)<60 &&
           fabs(at(t,start-305*ms)*scale-1200)<50 &&
           fabs(at(t,start-460*ms)*scale-1900)<60;
}

static double samples(unsigned ns) {
    return ns*(DG_SCAN_RATE/1e9);
}

// Lock to the trailing edge. The leading edge depends on the preceding
// colour. Bridge isolated losses using two observed edges, never the source.
static bool synchronize(const track *t,const raster *p,dg_scan_line *lines) {
    double line=samples(period(p)),sync=samples(p->sync);
    int last=-1;
    unsigned hits=0;
    for (size_t k=1;k<t->n && last<(int)p->h;) {
        if (!low(t,k)) { k++; continue; }
        size_t first=k;
        while (k<t->n && low(t,k)) k++;
        if (k==t->n) break;
        double size=(k-first)*HOP;
        double target=last<0 && p==&m1 ? sync+300*(DG_SCAN_RATE/1000) : sync;
        if (fabs(size-target)>.18*target) continue;
        double end=k*HOP-HOP*.5;
        double local=at(t,end-.5*sync)/1200;
#ifdef DG_STUDY_MEDIAN
        // Only the separate scan_median executable in the pedal experiment.
        if (p==&gray) {
            double f[49];
            for (int i=0;i<49;i++) {
                double v=at(t,end-.5*sync+(i-24)*HOP);
                int j=i;
                while (j>0 && f[j-1]>v) { f[j]=f[j-1]; j--; }
                f[j]=v;
            }
            local=f[24]/1200;
        }
#endif
        if (fabs(local-1)>.06) continue;
        // Refine the crossing of 1200 -> 1500 Hz in the black porch.
        double mid=1350*local;
        size_t j=k;
        while (j>first && t->v[j-1].hz>mid) j--;
        while (j<t->n && j<=k+4 && t->v[j].hz<mid && t->v[j].amplitude>t->gate) j++;
        if (j==first || j==t->n || j>k+4 || t->v[j].amplitude<=t->gate) continue;
        double rise=t->v[j].hz-t->v[j-1].hz;
        if (rise<=0) continue;
        end=(j-1+(mid-t->v[j-1].hz)/rise)*HOP-HOP*.5;
        if (last<0) {
            if (!header(t,p,end,1/local)) continue;
            last=0;
        } else {
            double distance=(end-lines[last].sync_end)/line;
            if (distance<.5 || distance>=8.5) continue;
            int span=(int)lround(distance);
            if (last+span>(int)p->h || fabs(distance/span-1)>.05) continue;
            double step=(end-lines[last].sync_end)/span;
            for (int i=0;i<span;i++) {
                lines[last+i].sync_end=lines[last].sync_end+i*step;
                lines[last+i].speed=line/step;
            }
            last+=span;
        }
        lines[last].sync_end=end;
        lines[last].detected=true;
        hits++;
        if (p==&m1 && last==(int)p->h-1) break;
    }
    // Martin has no terminal pulse. Extrapolate just the final period.
    if (last==(int)p->h-1) {
        lines[last].speed=lines[last-1].speed;
        double stop=lines[last].sync_end+(line-sync)/lines[last].speed;
        if (stop>t->n*HOP+.02*line) return false;
    } else if (last!=(int)p->h) return false;
    return hits>=p->h*3/4;
}

bool dg_scan_decode(dg_scan_mode mode,const double *audio,size_t count,
                    dg_scan_receiver receiver,uint8_t *rgb,dg_scan_line *trace) {
    const raster *p=profile(mode);
    if (!p || !audio || !rgb || receiver.window<65 || receiver.window>MAX_WINDOW ||
        !(receiver.window%2) || count<dg_scan_get_format(mode).samples*9/10) return false;
    track t={0};
    // Keep the timing detector fixed. Long video windows can reject 1200 Hz.
    if (!demodulate(&t,audio,count,SYNC_WINDOW)) return false;
    dg_scan_line lines[MAX_ROWS+1]={0};
    if (!synchronize(&t,p,lines)) { free(t.v); return false; }
    if (receiver.window!=SYNC_WINDOW) {
        free(t.v);
        if (!demodulate(&t,audio,count,receiver.window)) return false;
    }
    for (unsigned y=0;y<p->h;y++) {
        dg_scan_line *row=&lines[y];
        double origin=receiver.correct_time ? row->sync_end : lines[0].sync_end+y*samples(period(p));
        double step=receiver.correct_time ? 1/row->speed : 1;
        for (unsigned c=0;c<p->channels;c++) {
            double start=samples(p->porch+c*(p->w*p->pixel+p->gap));
            for (unsigned x=0;x<p->w;x++) {
                double hz=at(&t,origin+step*(start+(x+.5)*samples(p->pixel)));
                if (!hz) row->missing++;
                if (receiver.correct_tone) hz/=row->speed;
                uint8_t value=(uint8_t)lround(fmin(255,fmax(0,(hz-1500)*255/800)));
                uint8_t *out=rgb+3*(y*p->w+x);
                if (p==&gray) out[0]=out[1]=out[2]=value;
                else out[gbr[c]]=value;
            }
        }
        if (trace) trace[y]=*row;
    }
    free(t.v);
    return true;
}
