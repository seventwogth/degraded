#include "degraded/bridge.h"
#include "timebase.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { R=32, TAPS=2*R+1, PHASES=1024 };
struct dg_bridge {
    dg_clock position;
    uint64_t received,step,target,limit,slew;
    bool ended;
    size_t lanes;
    double (*bank)[TAPS];
    double history[];
};

// Centred Blackman-windowed sinc. Normalise each phase before linear
// interpolation so fractional delay does not modulate DC.
static void design(double *h,double phase,double cutoff) {
    const double pi=3.141592653589793;
    double sum=0;
    for (int i=-R;i<=R;++i) {
        double t=i-phase,x=pi*t/R;
        double window=fabs(t)>=R ? 0 : .42+.5*cos(x)+.08*cos(2*x);
        h[i+R]=window*(t==0 ? 2*cutoff : sin(2*pi*cutoff*t)/(pi*t));
        sum+=h[i+R];
    }
    for (int i=0;i<TAPS;++i) h[i]/=sum;
}

static dg_bridge *create(uint64_t step,uint64_t den,uint64_t phase,
                         uint64_t max_step,uint64_t slew,size_t lanes) {
    if (!den || den>UINT64_MAX/2 || step<(den+1)/2 || phase>=den ||
        max_step<step || max_step>2*den) return NULL;
    if (lanes>(SIZE_MAX-sizeof(dg_bridge))/TAPS/sizeof(double)) return NULL;
    dg_bridge *b=calloc(1,sizeof(*b)+lanes*TAPS*sizeof(double));
    if (!b) return NULL;
    b->lanes=lanes;
    b->position.denominator=den;
    b->position.now.remainder=phase;
    b->step=b->target=step;
    b->limit=max_step;
    b->slew=slew;
    if (step!=den || phase || slew) {
        b->bank=malloc((PHASES+1)*sizeof(*b->bank));
        if (!b->bank) { free(b); return NULL; }
        double cutoff=.4*fmin(1,(double)den/max_step);
        for (int i=0;i<=PHASES;++i) design(b->bank[i],(double)i/PHASES,cutoff);
    }
    return b;
}

dg_bridge *dg_bridge_create(uint64_t step,uint64_t den,uint64_t phase,
                            uint64_t max_step,uint64_t slew) {
    return create(step,den,phase,max_step,slew,1);
}

dg_bridge *dg_bridge_between(const dg_plan *from,dg_port tap,const dg_plan *to,dg_port feed) {
    if (!from || !to) return NULL;
    const dg_port_info *a=dg_plan_info(from,tap),*b=dg_plan_info(to,feed);
    if (!a || !b || b->kind!=DG_SOURCE) return NULL;
    dg_port_spec x=a->spec,y=b->spec;
    if (x.unit!=y.unit || x.channels!=y.channels || x.low<y.low || x.high>y.high ||
        (x.clock_id==y.clock_id && x.rate_hz!=y.rate_hz)) return NULL;
    return create(x.rate_hz,y.rate_hz,0,x.rate_hz,0,x.channels);
}

void dg_bridge_destroy(dg_bridge *b) {
    if (b) free(b->bank);
    free(b);
}

unsigned dg_bridge_latency(const dg_bridge *b) { return b->bank ? R : 0; }

bool dg_bridge_target(dg_bridge *b,uint64_t step) {
    if (!b->slew || step<(b->position.denominator+1)/2 || step>b->limit) return false;
    b->target=step;
    return true;
}

static double sample(const dg_bridge *b,size_t lane) {
    double p=dg_clock_phase(&b->position)*PHASES;
    unsigned k=p>=PHASES ? PHASES-1 : (unsigned)p;
    double frac=p-k,y=0;
    uint64_t tick=b->position.now.tick;
    for (int j=0;j<TAPS;++j) {
        if (j<R && tick<(unsigned)(R-j)) continue;
        uint64_t index=tick+j-R;
        if (index>=b->received) break;
        double h=b->bank[k][j]+frac*(b->bank[k+1][j]-b->bank[k][j]);
        y+=h*b->history[index%TAPS*b->lanes+lane];
    }
    return y;
}

static bool advance(dg_bridge *b) {
    if (b->step<b->target) b->step+=b->target-b->step>b->slew ? b->slew : b->target-b->step;
    if (b->step>b->target) b->step-=b->step-b->target>b->slew ? b->slew : b->step-b->target;
    uint64_t d=b->position.denominator;
    b->position.step=(dg_stamp){b->step/d,b->step%d};
    return dg_clock_advance(&b->position,1);
}

bool dg_bridge_process(dg_bridge *b,const double *in,size_t count,bool end,
                       double *out,size_t capacity,dg_transfer *r) {
    if (!b || !r) return false;
    *r=(dg_transfer){0};
    size_t lanes=b->lanes;
    if (count>SIZE_MAX/sizeof(double)/lanes || capacity>SIZE_MAX/sizeof(double)/lanes) return false;
    if ((count && (!in || b->ended)) || (capacity && !out) ||
        count>UINT64_MAX-b->received) return false;
    if (!b->bank) {
        size_t n=count<capacity ? count : capacity;
        if (n) memcpy(out,in,n*lanes*sizeof(*in));
        r->consumed=r->produced=n;
        b->received+=n;
    } else while (r->produced<capacity) {
        uint64_t t=b->position.now.tick;
        if (t>UINT64_MAX-2*R) return false;
        while (b->received<=t+R && r->consumed<count) {
            memcpy(b->history+b->received%TAPS*lanes,in+r->consumed*lanes,lanes*sizeof(*in));
            ++r->consumed;
            ++b->received;
        }
        if (t>=b->received || (b->received<=t+R && !b->ended && !end)) break;
        for (size_t k=0;k<lanes;++k) out[r->produced*lanes+k]=sample(b,k);
        ++r->produced;
        if (!advance(b)) return false;
    }
    if (end && r->consumed==count) b->ended=true;
    r->finished=b->ended && (!b->bank || b->position.now.tick>=b->received);
    return true;
}
