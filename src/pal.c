#include "degraded/pal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    H=DG_PAL_H, W=DG_PAL_WIDTH, ACTIVE=252, SYNC=113,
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

// Centred offline FIR with edge extension, as in experiments/pal-fir.
// Copying the whole input to scratch permits in-place filtering of one line.
static void filter(double *restrict row,const double *restrict h,double *restrict scratch) {
    for (int i=0;i<RADIUS;++i) {
        scratch[i]=row[0];
        scratch[RADIUS+W+i]=row[W-1];
    }
    memcpy(scratch+RADIUS,row,W*sizeof(double));
    memset(row,0,W*sizeof(double));
    for (int j=0;j<TAPS;++j)
        for (int i=0;i<W;++i) row[i]+=scratch[i+j]*h[TAPS-1-j];
}

struct dg_pal_encoder { filters f; };

dg_pal_encoder *dg_pal_encoder_create(void) {
    dg_pal_encoder *e=malloc(sizeof(*e));
    if (e) setup(&e->f);
    return e;
}

void dg_pal_encoder_destroy(dg_pal_encoder *e) { free(e); }

void dg_pal_encode(dg_pal_encoder *e,uint64_t index,bool burst,
                   const double rgb[DG_PAL_RGB], double out[DG_PAL_H]) {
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
    // 283.7516 cycles/H. Both oscillator phase and PAL switch repeat after 2500 H.
    int base=(int)(index%2500)*H;
    int sign=index%2 ? -1 : 1;
    memset(out,0,H*sizeof(double));
    for (int i=0;i<SYNC;++i) out[i]=-0.3;
    if (burst)
        for (int i=BURST;i<BURST_END;++i)
            out[i]=0.15*sin(omega*(base+i)+sign*3*pi/4);
    for (int i=0;i<W;++i) {
        double p=omega*(base+ACTIVE+i);
        out[ACTIVE+i]=0.7*(f->y[i]+f->u[i]*sin(p)+sign*f->v[i]*cos(p));
    }
}

struct dg_pal_receiver {
    filters f;
    unsigned lag;
    struct {
        uint64_t n,fall,start,previous;
        bool low,pending,strong;
        double last_phase;
    } clock;
    double ring[H];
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
}

static double at(const dg_pal_receiver *r,unsigned j) {
    return r->ring[(r->clock.start+j)%H];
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

static void decode_line(dg_pal_receiver *r) {
    dg_pal_line *line=&r->line;
    line->start=r->clock.start;
    double dc=fit(r);
    bool strong=line->burst_v>=0.03;
    int sign=0;
    // After removing carrier advance, the swing of adjacent bursts is
    // +/-270 degrees. A missing burst invalidates the pair, not the sync.
    if (strong && r->clock.strong && line->start-r->clock.previous==H) {
        double d=sin(line->burst_rad-r->clock.last_phase-omega*H);
        if (fabs(d)>0.8) sign=d<0 ? 1 : -1;
    }
    r->clock.previous=line->start;
    r->clock.last_phase=line->burst_rad;
    r->clock.strong=strong;
    line->sign=sign;
    line->state=sign ? DG_PAL_COLOR : strong ? DG_PAL_ACQUIRING : DG_PAL_NO_BURST;

    filters *f=&r->f;
    double phase=line->burst_rad-sign*3*pi/4;
    for (int j=0;j<W;++j) {
        f->y[j]=(at(r,ACTIVE+j)-dc)/0.7;
        if (sign) {
            double p=omega*(ACTIVE+j)+phase;
            r->s[j]=sin(p);
            r->c[j]=sign*cos(p);
            f->u[j]=2*f->y[j]*r->s[j];
            f->v[j]=2*f->y[j]*r->c[j];
        }
    }
    if (sign) {
        filter(f->u,f->chroma,f->scratch);
        filter(f->v,f->chroma,f->scratch);
        for (int j=0;j<W;++j)
            f->y[j]-=f->u[j]*r->s[j]+f->v[j]*r->c[j];
    }
    filter(f->y,sign ? f->luma : f->mono,f->scratch);
    for (int j=0;j<W;++j) {
        double y=f->y[j];
        double red=sign ? y+f->v[j]/0.877 : y;
        double blue=sign ? y+f->u[j]/0.493 : y;
        double green=sign ? (y-0.299*red-0.114*blue)/0.587 : y;
        line->rgb[3*j]=byte(red);
        line->rgb[3*j+1]=byte(green);
        line->rgb[3*j+2]=byte(blue);
    }
}

bool dg_pal_decode(dg_pal_receiver *r,const double *video,const double *sync,
                   size_t count,dg_pal_sink sink,void *context) {
    if (!r || !sink || (count && (!video || !sync)) ||
        count>UINT64_MAX-r->clock.n || count>SIZE_MAX/sizeof(double)) return false;
    for (size_t i=0;i<count;++i)
        if (!isfinite(video[i]) || !isfinite(sync[i])) return false;
    for (size_t i=0;i<count;++i) {
        uint64_t n=r->clock.n++;
        r->ring[n%H]=video[i];
        bool low=sync[i]<-0.15;
        if (low && !r->clock.low) r->clock.fall=n;
        if (!low && r->clock.low && !r->clock.pending && r->clock.fall>=r->lag) {
            uint64_t width=n-r->clock.fall;
            uint64_t start=r->clock.fall-r->lag;
            // Reject a shortened startup pulse. An echo can lengthen a full pulse.
            if (width>=SYNC-4 && width<=SYNC+4 && (start>=12 || width>=SYNC)) {
                r->clock.start=start;
                r->clock.pending=true;
            }
        }
        r->clock.low=low;
        if (r->clock.pending && n-r->clock.start==ACTIVE+W-1) {
            decode_line(r);
            r->clock.pending=false;
            if (!sink(context,&r->line)) return false;
        }
    }
    return true;
}
