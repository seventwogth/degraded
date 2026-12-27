#include "degraded/pal.h"
#include "pal625.h"
#include "frontend.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum {
    H=DG_PAL_H, W=DG_PAL_WIDTH, ACTIVE=252, SYNC=113, RING=2048,
    BURST=134, BURST_END=188, N=BURST_END-BURST,
    RADIUS=48, TAPS=2*RADIUS+1
};
static const double pi=3.141592653589793;
static const double omega=2*3.141592653589793*4433618.75/DG_PAL_RATE;

typedef struct {
    double luma[TAPS],chroma[TAPS],mono[TAPS],scratch[W+2*RADIUS];
    double y[W],u[W],v[W];
} filters;

static void design(double h[TAPS],double hz) {
    double sum=0;
    for (int i=0;i<TAPS;++i) {
        double x=2*pi*hz/DG_PAL_RATE*(i-RADIUS);
        h[i]=(x==0 ? 1 : sin(x)/x)*(0.54-0.46*cos(2*pi*i/(TAPS-1)));
        sum+=h[i];
    }
    for (int i=0;i<TAPS;++i) h[i]/=sum;
}

static void setup(filters *f) {
    design(f->luma,5e6);
    design(f->chroma,1e6);
    design(f->mono,2e6);
}

static void filter(double *row,const double *h,double *scratch) {
    pal625_filter(row,h,scratch,RADIUS,false);
}

struct dg_pal_encoder {
    filters f;
    dg_clock carrier;
    double step;
};

void pal625_carrier(dg_pal_encoder *e,const dg_clock *cycles_per_line) {
    e->carrier=*cycles_per_line;
    e->step=2*pi*dg_clock_rate(&e->carrier)/H;
    // Only the fractional cycles affect the start phase. With a step
    // below one even the last uint64_t line index fits the accumulator.
    e->carrier.step.tick=0;
}

dg_pal_encoder *dg_pal_encoder_create(void) {
    dg_pal_encoder *e=calloc(1,sizeof(*e));
    if (e) setup(&e->f);
    return e;
}

void dg_pal_encoder_destroy(dg_pal_encoder *e) { free(e); }

void dg_pal_encode(dg_pal_encoder *e,uint64_t index,bool burst,
                   const double rgb[DG_PAL_RGB], double out[DG_PAL_H]) {
    // 283.7516 cycles/H. Both oscillator phase and PAL switch repeat after 2500 H.
    int base=(int)(index%DG_PAL_CYCLE)*H;
    int sign=index%2 ? -1 : 1;
    double phase=0;
    if (e->step) {
        dg_clock carrier=e->carrier;
        dg_clock_advance(&carrier,index);
        phase=2*pi*dg_clock_phase(&carrier);
    }
    memset(out,0,H*sizeof(double));
    for (int i=0;i<SYNC;++i) out[i]=-0.3;
    if (burst)
        for (int i=BURST;i<BURST_END;++i)
            out[i]=0.15*sin((e->step ? phase+e->step*i : omega*(base+i))+sign*3*pi/4);
    if (!rgb) return;
    filters *f=&e->f;
    for (int i=0;i<W;++i) {
        double red=rgb[3*i],green=rgb[3*i+1],blue=rgb[3*i+2];
        double y=0.299*red+0.587*green+0.114*blue;
        f->y[i]=y;
        f->u[i]=0.493*(blue-y);
        f->v[i]=0.877*(red-y);
    }
    filter(f->y,f->luma,f->scratch);
    filter(f->u,f->chroma,f->scratch);
    filter(f->v,f->chroma,f->scratch);
    for (int i=0;i<W;++i) {
        double p=e->step ? phase+e->step*(ACTIVE+i) : omega*(base+ACTIVE+i);
        out[ACTIVE+i]=0.7*(f->y[i]+f->u[i]*sin(p)+sign*f->v[i]*cos(p));
    }
}

typedef struct {
    uint64_t origin,pulse;
    unsigned field;
    double phase,horizontal,frequency,vertical,roll,colour,load;
} flywheel;

struct dg_pal_receiver {
    filters f;
    unsigned lag;
    bool hold,pll;
    double free_period,sync_delay,field_period,colour_rate;
    struct {
        uint64_t n,fall,start,previous;
        bool low,pending,strong;
        double last_phase;
        field_clock vertical;
        flywheel wheel;
        pal_pll loop;
        double last_sync,fall_time;
    } clock;
    double ring[RING],sweep[ACTIVE+W];
    double s[W],c[W];
    dg_pal_line line;
};

dg_pal_receiver *dg_pal_receiver_create(unsigned sync_lag) {
    if (sync_lag>DG_PAL_MAX_LAG) return NULL;
    dg_pal_receiver *r=calloc(1,sizeof(*r));
    if (r) {
        setup(&r->f);
        r->lag=sync_lag;
    }
    return r;
}

void dg_pal_receiver_destroy(dg_pal_receiver *r) { free(r); }

void dg_pal_receiver_reset(dg_pal_receiver *r) {
    // Each candidate must receive a complete burst and active area before decode.
    memset(&r->clock,0,sizeof r->clock);
    memset(&r->line,0,sizeof r->line);
    r->clock.loop.period=r->clock.loop.free_period=r->free_period;
    r->clock.loop.frame.period=r->clock.loop.frame.base=r->field_period;
    r->clock.loop.colour.rate=r->clock.loop.colour.base=r->colour_rate;
    r->clock.wheel.colour=1;
    r->clock.wheel.load=.12;
}

void dg_pal_receiver_flywheel(dg_pal_receiver *r,bool enabled) {
    r->pll=false;
    r->hold=enabled;
    dg_pal_receiver_reset(r);
}

bool dg_pal_receiver_pll(dg_pal_receiver *r,double ppm,double delay) {
    if (!r || !(fabs(ppm)<=2000 && delay>=0 && delay<=DG_PAL_MAX_LAG+1)) return false;
    r->free_period=H/(1+ppm*1e-6);
    r->sync_delay=delay;
    r->pll=r->hold=true;
    return dg_pal_receiver_oscillators(r,0,0);
}

bool dg_pal_receiver_oscillators(dg_pal_receiver *r,double field_ppm,double colour_ppm) {
    if (!r || !r->pll || !(fabs(field_ppm)<=20000 && fabs(colour_ppm)<=2000)) return false;
    r->field_period=DG_PAL_FIELD/(1+field_ppm*1e-6);
    r->colour_rate=omega*(1+colour_ppm*1e-6);
    dg_pal_receiver_reset(r);
    return true;
}

static double at(const dg_pal_receiver *r,unsigned j) {
    return r->pll ? r->sweep[j] : r->ring[(r->clock.start+j)%RING];
}

// Fractional-delay interpolation of the actual CVBS, including burst.
// A full sweep is buffered so neither the future period nor the input
// sample grid determines the positions of the active pixels.
static void sample_sweep(dg_pal_receiver *r) {
    const pal_pll *p=&r->clock.loop;
    for (int j=BURST;j<ACTIVE+W;++j) {
        double t=p->start+j*(p->period/H);
        uint64_t i=(uint64_t)t;
        double f=t-i;
        double a=r->ring[(i-1)%RING],b=r->ring[i%RING],
               c=r->ring[(i+1)%RING],d=r->ring[(i+2)%RING];
        r->sweep[j]=b+.5*f*(c-a+f*(2*a-5*b+4*c-d+f*(3*(b-c)+d-a)));
    }
}

static double fit(dg_pal_receiver *r) {
    // Fit a*sin(p) + b*cos(p) + DC to the finite burst. Centre the two
    // basis functions first, since the window covers a noninteger cycle count.
    double s=0,c=0,v=0,ss=0,cc=0,sc=0,sv=0,cv=0;
    for (int j=BURST;j<BURST_END;++j) {
        double x=sin(omega*j),y=cos(omega*j),z=at(r,j);
        s+=x; c+=y; v+=z;
        ss+=x*x; cc+=y*y; sc+=x*y; sv+=x*z; cv+=y*z;
    }
    ss-=s*s/N; cc-=c*c/N; sc-=s*c/N; sv-=s*v/N; cv-=c*v/N;
    double det=ss*cc-sc*sc;
    double a=(sv*cc-cv*sc)/det,b=(cv*ss-sv*sc)/det;
    r->line.burst_v=hypot(a,b);
    r->line.burst_rad=atan2(b,a);
    return (v-a*s-b*c)/N;
}

static uint8_t byte(double x) {
    return (uint8_t)nearbyint(255*fmax(0,fmin(1,x)));
}

// After the first identified colour field, keep time through missed
// pulses. The nominal sample grid stays fixed for the recorder. Observed
// sync edges discipline the beam separately, including during recovery.
static void sweep(dg_pal_receiver *r) {
    dg_pal_line *l=&r->line;
    flywheel *w=&r->clock.wheel;
    field_clock *v=&r->clock.vertical;
    if (!w->field) {
        pal625_label(v,l,omega);
        if (!l->field) return;
        w->field=l->field;
        w->origin=l->origin;
        w->phase=l->phase_rad;
        w->colour=1;
        w->load=.12;
    }
    if (l->start-w->origin>=DG_PAL_FIELD) {
        w->origin+=DG_PAL_FIELD;
        w->field=w->field%8+1;
        w->phase=remainder(w->phase+3*pi/4,2*pi);
    }
    l->origin=w->origin;
    l->field=w->field;
    l->phase_rad=w->phase;
    l->number=(w->field%2 ? 1 : 314)+(unsigned)((l->start-w->origin)/H);
    // Horizontal sync reappears during vertical blanking, before the
    // picture. Let the oscillator pull in on these pulses as well.
    double edge=w->pulse<l->start ? -(double)(l->start-w->pulse) : (double)(w->pulse-l->start);
    l->h_sync=fabs(edge)<=35;
    if (l->h_sync) {
        double err=edge-w->horizontal;
        w->frequency=.9*w->frequency+.014*err;
        w->horizontal+=.22*err+w->frequency;
    } else {
        w->frequency+=.06*(.61-w->frequency);
        w->horizontal+=w->frequency;
    }
    w->horizontal=remainder(w->horizontal,H);
    int row=dg_pal625_row(l->number-1);
    if (row<0) return;
    l->v_sync=v->aligned && v->origin==w->origin;
    if (row<2) {
        // A missed vertical group lets the free-running oscillator drift.
        // On return, pull in along the shorter arc of the 625-row raster.
        w->roll=l->v_sync ? .28*w->roll : .72*w->roll+5.6;
        w->vertical=remainder((l->v_sync ? .58 : 1)*w->vertical+w->roll,625);
    }
    l->h_error=w->horizontal;
    l->v_error=w->vertical;
}

static void decode_line(dg_pal_receiver *r) {
    dg_pal_line *line=&r->line;
    // A borrowed record is reused. Never carry beam/lock metadata into blanking.
    // RGB is fully overwritten below.
    memset(line,0,offsetof(dg_pal_line,rgb));
    memset(&line->h_sync,0,sizeof(*line)-offsetof(dg_pal_line,h_sync));
    line->start=r->clock.start;
    double dc=fit(r);
    bool strong=line->burst_v>=0.03;
    int sign=0;
    // After removing carrier advance, the swing of adjacent bursts is
    // +/-270 degrees. A missing burst invalidates the pair, not the sync.
    if (strong && r->clock.strong && (r->pll || line->start-r->clock.previous==H)) {
        double d=sin(line->burst_rad-r->clock.last_phase-omega*H);
        if (fabs(d)>0.8) sign=d<0 ? 1 : -1;
    }
    r->clock.previous=line->start;
    r->clock.last_phase=line->burst_rad;
    r->clock.strong=strong;
    line->sign=sign;
    line->state=sign ? DG_PAL_COLOR : strong ? DG_PAL_ACQUIRING : DG_PAL_NO_BURST;

    double step=omega,phase=line->burst_rad-sign*3*pi/4;
    if (r->pll) {
        phase=pal_pll_colour(&r->clock.loop,line,omega,(BURST+BURST_END-1)*.5,&step);
        pal_pll_line(&r->clock.loop,line,omega);
        if (!line->c_locked) {
            sign=0;
            if (strong) line->state=DG_PAL_ACQUIRING;
        }
    } else if (r->hold) sweep(r);
    else pal625_label(&r->clock.vertical,line,omega);
    int left,right;
    pal625_window(line->number,&left,&right);
    filters *f=&r->f;
    for (int j=0;j<W;++j) {
        f->y[j]=j>=left && j<right ? (at(r,ACTIVE+j)-dc)/0.7 : 0;
        if (sign) {
            double p=step*(ACTIVE+j)+phase;
            r->s[j]=sin(p);
            r->c[j]=sign*cos(p);
            f->u[j]=2*f->y[j]*r->s[j];
            f->v[j]=2*f->y[j]*r->c[j];
        }
    }
    if (sign) {
        pal625_filter(f->u,f->chroma,f->scratch,RADIUS,line->field!=0);
        pal625_filter(f->v,f->chroma,f->scratch,RADIUS,line->field!=0);
        for (int j=0;j<W;++j)
            f->y[j]-=f->u[j]*r->s[j]+f->v[j]*r->c[j];
    }
    filter(f->y,sign ? f->luma : f->mono,f->scratch);
    double saturation=1;
    if (r->hold && line->field && dg_pal625_row(line->number-1)>=0) {
        flywheel *w=&r->clock.wheel;
        // Suppress colour without a reference, recover gain gradually.
        w->colour+=sign ? .018*(1-w->colour) : -.26*w->colour;
        line->saturation=sign ? w->colour : 0;
        saturation=line->saturation;
        // A slow supply sags as the beam draws more current. Estimate
        // load from linearised luma and let the raster grow about centre.
        double load=0;
        for (int j=left;j<right;++j) {
            double y=fmax(0,fmin(1,f->y[j]));
            load+=y*y;
        }
        w->load+=.004*(load/(right-left)-w->load);
        line->expansion=.043*(w->load-.12);
    }
    for (int j=0;j<W;++j) {
        if (j<left || j>=right) {
            memset(line->rgb+3*j,0,3);
            continue;
        }
        double y=f->y[j];
        double red=sign ? y+saturation*f->v[j]/0.877 : y;
        double blue=sign ? y+saturation*f->u[j]/0.493 : y;
        double green=sign ? (y-0.299*red-0.114*blue)/0.587 : y;
        line->rgb[3*j]=byte(red);
        line->rgb[3*j+1]=byte(green);
        line->rgb[3*j+2]=byte(blue);
    }
}

static bool decode(dg_pal_receiver *r,pal_input *front,const double *video,const double *sync,
                   size_t count,dg_pal_sink sink,void *context) {
    if (!r || !sink || (count && (!video || !sync)) ||
        count>UINT64_MAX-r->clock.n || count>SIZE_MAX/sizeof(double)) return false;
    for (size_t i=0;i<count;++i)
        if (!isfinite(video[i]) || !isfinite(sync[i])) return false;
    for (size_t i=0;i<count;++i) {
        uint64_t n=r->clock.n++;
        r->ring[n%RING]=video[i];
        bool low=sync[i]<-0.15;
        if (r->pll) {
            pal_pll *p=&r->clock.loop;
            if (front) {
                pal_pulse event;
                if (pal_input_sample(front,video[i],sync[i],&r->ring[n%RING],&event)) {
                    if (front->report && !front->report(front->context,&event)) return false;
                    double delay=front->measured_delay ? front->branch_delay : r->sync_delay;
                    pal_pll_pulse(p,event.fall-delay,event.rise-event.fall);
                }
            } else if (low!=r->clock.low) {
                double crossing=n+.5-(sync[i]+.15)/(sync[i]-r->clock.last_sync);
                if (low) r->clock.fall_time=crossing;
                else pal_pll_pulse(p,r->clock.fall_time-r->sync_delay,crossing-r->clock.fall_time);
            }
            r->clock.last_sync=sync[i];
            r->clock.low=low;
            if (p->running && n>=p->start+1512) {
                r->clock.start=(uint64_t)round(p->start);
                sample_sweep(r);
                decode_line(r);
                if (!sink(context,&r->line)) return false;
            }
            continue;
        }
        if (low && !r->clock.low) r->clock.fall=n;
        if (!low && r->clock.low && r->clock.fall>=r->lag) {
            uint64_t width=n-r->clock.fall;
            uint64_t start=r->clock.fall-r->lag;
            pal625_pulse(&r->clock.vertical,start,width);
            if (r->hold && width>=SYNC-8 && width<=SYNC+8) r->clock.wheel.pulse=start;
            // Reject a shortened startup pulse. An echo can lengthen a full pulse.
            if (!r->clock.pending && width>=SYNC-4 && width<=SYNC+4 && (start>=12 || width>=SYNC)) {
                r->clock.start=start;
                r->clock.pending=true;
            }
        }
        r->clock.low=low;
        if (r->clock.pending && n-r->clock.start==ACTIVE+W-1) {
            decode_line(r);
            r->clock.pending=r->clock.wheel.field && r->clock.start<=UINT64_MAX-H;
            if (r->clock.pending) r->clock.start+=H;
            if (!sink(context,&r->line)) return false;
        }
    }
    return true;
}

bool dg_pal_decode(dg_pal_receiver *r,const double *video,const double *sync,
                   size_t count,dg_pal_sink sink,void *context) {
    return decode(r,NULL,video,sync,count,sink,context);
}

bool pal625_receive(dg_pal_receiver *r,pal_input *front,const double *video,const double *sync,
                    size_t count,dg_pal_sink sink,void *context) {
    if (!r || !r->pll || !front || !sink || (count && (!video || !sync))) return false;
    if (!count) return true;
    if (!front->ready) {
        size_t n=PAL_SEARCH_SAMPLES-front->buffered;
        if (n>count) n=count;
        memcpy(front->video+front->buffered,video,n*sizeof(double));
        memcpy(front->sync+front->buffered,sync,n*sizeof(double));
        front->buffered+=(unsigned)n;
        if (front->buffered<PAL_SEARCH_SAMPLES) return true;
        pal_input_acquire(front);
        if (!decode(r,front,front->video,front->sync,front->buffered,sink,context)) return false;
        video+=n;
        sync+=n;
        count-=n;
    }
    return decode(r,front,video,sync,count,sink,context);
}
