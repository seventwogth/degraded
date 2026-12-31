#include "vhs_internal.h"
#include "degraded/tape.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    double age,span,strength,centre,velocity,width;
    double attack,release;
} incident;

typedef struct {
    double u[W],v[W];
    int8_t sign[W]; // PAL switch, zero for unavailable colour.
} chroma_line;

typedef struct {
    const dg_vhs_tape *tape;
    double *output;
    dg_vhs_options opt;
    dg_vhs_probe probe;
    void *context;
    components signal, readout, history[2];
    chroma_line comb[2];
    double post[2*RADIUS+1],scratch[W+2*RADIUS];
    double sn[W],cs[W],prior_i,prior_q,jitter;
    double drift,speed,slip,skew,flutter,pressure;
    double tension,head_error,settling,switch_error,noise_floor,line_level;
    double damage_rate;
    dg_rf_detector detector;
    incident crease,stall,fade;
    double wander,azimuth,level,servo,head_end;
    uint64_t prior_start,origin;
    unsigned rows;
    bool seen;
} deck;

static double clip(double x,double a,double b) { return fmin(b,fmax(a,x)); }

static uint32_t mix(uint32_t n) {
    n^=n>>16; n*=0x7feb352du;
    n^=n>>15; n*=0x846ca68bu;
    return n^(n>>16);
}

static double noise(uint32_t *state) {
    *state=*state*1664525u+1013904223u;
    return (double)(*state>>8)/8388608.-1;
}

// Each process has its own clock. A crease belongs to the tape and
// survives a change of player. Starting positions include fractions of H
// expressed here in fields. No random draws depend on the buffer size.
static void trigger(incident *e,uint32_t key,double rate,double duration) {
    e->age+=1;
    if (e->age<e->span || key>=(1-exp(-rate/50))*4294967296.) return;
    uint32_t rng=mix(key+1);
    e->age=-.5*(1+noise(&rng));
    // A population of short disturbances with a tail of longer losses.
    // The attack and recovery times are fractions of this incident's life.
    double u=.5*(1+noise(&rng));
    e->span=duration*(.18+2.46*u*u);
    e->strength=.82+.49*noise(&rng);
    e->attack=.18+.15*noise(&rng);
    e->release=.36+.23*noise(&rng);
    e->centre=.50+.40*noise(&rng);
    e->velocity=.92*noise(&rng);
    e->width=.075+.055*noise(&rng);
}

static double envelope(const incident *e,double t) {
    double age=e->age+t;
    if (age<=0 || age>=e->span) return 0;
    double u=age/e->span;
    double a=fmin(1,fmin(u/e->attack,(1-u)/e->release));
    return e->strength*a*a*(3-2*a);
}

static double crease_at(const incident *e,double t) {
    double strength=envelope(e,t);
    if (!strength) return 0;
    double centre=e->centre+e->velocity*((e->age+t)/e->span-.5);
    double y=(t-centre)/e->width;
    return strength*exp(-.5*y*y);
}

static double sample(const double *x,double p) {
    p=clip(p,0,W-1);
    int i=(int)p;
    return i==W-1 ? x[i] : x[i]+(p-i)*(x[i+1]-x[i]);
}

// Centred off-line low pass. Extend the ends of each scan during convolution.
void vhs_lowpass(double *h,double mhz) {
    double sum=0;
    for (int i=-RADIUS;i<=RADIUS;++i) {
        double x=radians_mhz*mhz*i;
        h[i+RADIUS]=(i ? sin(x)/x : 1)*(.54+.46*cos(turn*i/(2*RADIUS)));
        sum+=h[i+RADIUS];
    }
    for (int i=0;i<=2*RADIUS;++i) h[i]/=sum;
}

// Add electronics noise and the competing carrier once, preserving the
// draw order of the original discriminator even with the detector off.
static void preamp(double *i,double *q,double sigma,double spur,uint32_t *rng) {
    *i+=sigma*noise(rng);
    *q+=sigma*noise(rng);
    if (spur!=0) {
        double a=radians_mhz*spur;
        *i+=.10*cos(a);
        *q+=.10*sin(a);
    }
}

static void observe_rf(dg_rf_detector *detector,dg_vhs_trace *t,unsigned j,double rf) {
    dg_rf_state previous=detector->state;
    dg_rf_state state=dg_rf_step(detector,rf);
    if (state!=DG_RF_OK && previous==DG_RF_OK) {
        if (!t->rf_events) t->rf_first=j;
        ++t->rf_events;
    }
    t->rf_drop_samples+=state==DG_RF_DROP;
    t->rf_loss_samples+=state==DG_RF_LOSS;
    t->rf_min=fmin(t->rf_min,rf);
    t->rf_rms+=rf*rf;
}

// Quadrature phase discriminator. The phase difference discards magnitude.
static double fm_read(deck *d,double i,double q) {
    double delta=atan2(q*d->prior_i-i*d->prior_q,i*d->prior_i+q*d->prior_q);
    d->prior_i=i; d->prior_q=q;
    return clip(delta/radians_mhz-4.1,-.12,.86);
}

// Smooth variation in the density of damage along the tape. Each knot
// has mean one for a uniform hash. Random access needs no player history.
static double wear(uint32_t track,uint32_t seed,unsigned period) {
    uint32_t index=track/period;
    double t=(track%period)/(double)period;
    double a=mix(index+seed)/4294967296.,b=mix(index+1+seed)/4294967296.;
    return .15+2.55*(a*a+(b*b-a*a)*t*t*(3-2*t));
}

// One track per field. A slipping transport accumulates a transverse
// offset, in track pitches. The opposite head azimuth recurs every two
// pitches. These are illustrative dynamics, not a calibrated servo.
static void advance(deck *d,uint32_t track) {
    uint32_t rng=mix(track^mix(d->opt.player_seed^0x82ada27bu));
    d->speed=.94*d->speed+.008*noise(&rng);
    d->slip=remainder(d->slip+.012+d->speed,2);
    d->drift=.89*d->drift+.42*noise(&rng);
    d->skew=.72*d->skew+.55*noise(&rng);
    // The drum clock remains periodic. Residual phase and settling after
    // switching depend on the preceding field and the current tape tension.
    uint32_t mech=mix(track^mix(d->opt.player_seed^0x5b20c7f1u));
    d->tension=.978*d->tension+.21*noise(&mech);
    d->noise_floor=.93*d->noise_floor+.37*noise(&mech);
    double mismatch=6*d->tension+3*d->skew+2*noise(&mech);
    if (!d->seen) d->head_error=26+4*noise(&mech); // initial acquisition
    d->head_error=.85*d->head_error+.15*mismatch;
    d->settling=clip(5+.21*fabs(d->head_error)+3*d->pressure+2*noise(&mech),2,18);
    d->switch_error=clip(.5+.5*d->tension+.45*noise(&mech),.04,1.6);
    d->damage_rate=d->opt.dropouts;
    if (d->tape->map==MAP_CLUSTERED) {
        uint32_t seed=d->opt.tape_seed;
        d->damage_rate*=.8*wear(track,mix(seed^0x96fbc721u),37)
                       +.2*wear(track,mix(seed^0xab8d6013u),7);
    }
    if (!d->opt.instability) return;
    double rate=d->opt.event_rate;
    trigger(&d->crease,mix(track^mix(d->opt.tape_seed^0xe419b591u)),.44*rate,8);
    trigger(&d->stall,mix(track^mix(d->opt.player_seed^0x7a1ab253u)),.30*rate,12);
    trigger(&d->fade,mix(track^mix(d->opt.player_seed^0xb76cb89fu)),.26*rate,9);
    d->wander=.95*d->wander+.29*noise(&rng);
    d->head_end=clip(6.5+d->opt.instability*(2.5*d->skew+2*noise(&rng)),2.5,18);
}

// Regeneration failure on the vertical group. Leave the initial leader
// intact so the receiver can acquire its first field from the signal.
static void vertical_sync(deck *d,uint64_t origin) {
    if (!origin) return;
    double loss=d->opt.instability*envelope(&d->stall,0);
    double gain=clip(1-1.12*loss,.04,1);
    if (gain==1) return;
    for (int i=0;i<5*H/2;++i)
        d->output[origin+i]=(float)(gain*d->output[origin+i]);
}

// Emit impaired composite sync and burst, upstream of the TV. The colour
// reference can lose amplitude and rotate independently of active chroma.
static void porch(deck *d,dg_vhs_trace *t,const vhs_line *l,uint32_t *rng) {
    enum { SYNC=113, BURST=134, END=188 };
    double a=d->opt.instability;
    double loss=1-t->contact;
    double fault=t->crease+.65*t->slip+.20*loss;
    double err=a*(1.2*d->flutter+1.8*d->wander)+fault*(12*d->pressure+6*noise(rng));
    int shift=(int)round(clip(err,-27,16));
    t->sync_gain=clip(1-.94*fault+.08*noise(rng)*a,.02,1);
    t->burst_gain=clip(1-1.06*t->fade-.85*fault-.21*loss+.09*a*d->azimuth,0,1.12);
    t->burst_error=.10*a*d->azimuth+(.25*loss+.5*t->fade)*noise(rng);
    double *out=d->output+l->start;
    // The 36 samples of front porch belong to this sync pulse.
    for (int i=-27;i<BURST;++i)
        out[i]=(float)(i>=shift && i<shift+SYNC ? -.3*t->sync_gain : 0);
    for (int i=BURST;i<END;++i) {
        double phase=l->burst_rad+t->burst_error+radians_mhz*4.43361875*i;
        out[i]=(float)(t->burst_gain*l->burst_v*sin(phase)+.002*a*noise(rng));
    }
}

static void patch(dg_vhs_trace *t,int centre,int width,int left,int right) {
    int first=centre-width/2,last=first+width;
    if (first<left) first=left;
    if (last>right) last=right;
    if (first<last) {
        t->first=(unsigned)first;
        t->length=(unsigned)(last-first);
    }
}

// Preserve the tape map of the original worn and tracking profiles.
static uint32_t defect(dg_vhs_trace *t,uint32_t track,unsigned row,uint32_t seed,
                       int left,int right) {
    uint32_t cell=mix((track*48+row/6)^mix(seed));
    uint32_t spot=mix(cell+1+row%6);
    unsigned span=1+mix(cell+8)%4;
    unsigned start=mix(cell+9)%(7-span);
    if (cell%36 || row%6<start || row%6>=start+span) return cell;
    int centre=(int)(mix(cell+10)%W);
    int slope=(int)(mix(cell+11)%43)-21;
    centre+=slope*((int)(row%6)-(int)start);
    int width=24+(int)(mix(cell+12)%294)+(int)(spot%53);
    patch(t,centre,width,left,right);
    return cell;
}

// Adjustable damage can start on any scan. Look back within the current
// track for a slanted, tapered patch. The newest one wins on overlap.
// Positions are properties of the tape and never consume player noise.
static uint32_t damage(dg_vhs_trace *t,uint32_t track,unsigned row,uint32_t tape_seed,double rate,
                       int left,int right) {
    uint32_t address=track*288u+row;
    uint32_t seed=mix(tape_seed^0x727eff41u);
    for (unsigned age=0;age<=row && age<7;++age) {
        uint32_t spot=mix((address-age)^seed);
        if (spot>=rate*(4294967296./288)) continue;
        uint32_t shape=mix(spot+1);
        // Short gaps are common, a few extend over seven scans.
        double size=(shape>>8)/16777216.;
        unsigned span=1+(unsigned)(7*size*size);
        if (age>=span) continue;
        int centre=(int)(mix(spot+2)%W);
        int slope=(int)(mix(spot+3)%43)-21;
        double y=(2.*age+1)/span-1;
        int width=(int)((48+mix(spot+4)%330)*sqrt(1-y*y));
        patch(t,centre+slope*(int)age,width,left,right);
        if (t->length) return shape;
    }
    return 0;
}

// Unwrap the drum. The projection of the longitudinal advance onto
// the track normal is the pitch. One complete scan lasts one PAL field.
static void scan(dg_vhs_trace *t,const dg_vhs_scar *scar,uint64_t origin,int left,int right) {
    const double step=vhs_step_mm,advance=vhs_advance_mm;
    const double sn=.001*vhs_pitch_um/advance,cs=sqrt(1-sn*sn);
    double along=(t->start-origin+ACTIVE)*step;
    double normal=t->cross_um*.001;
    t->x_mm=t->track*advance+along*cs+normal*sn;
    t->y_mm=along*sn-normal*cs;
    if (!scar->radius_mm) return;

    // Intersect the head centreline with the disk, in samples. Clip before
    // converting to integers. The upper bound is exclusive.
    double dx=scar->x_mm-t->x_mm,dy=scar->y_mm-t->y_mm;
    double across=dx*sn-dy*cs;
    if (fabs(across)>=scar->radius_mm) return;
    double centre=dx*cs+dy*sn;
    double half=sqrt(scar->radius_mm*scar->radius_mm-across*across);
    int a=(int)clip(ceil((centre-half)/step),left,right);
    int b=(int)clip(ceil((centre+half)/step),left,right);
    if (a<b) {
        t->scar_first=(unsigned)a;
        t->scar_length=(unsigned)(b-a);
    }
}

static double depth_at(unsigned j,unsigned first,unsigned length) {
    if (j<first || j>=first+length) return 0;
    unsigned n=j-first;
    return fmin(1,fmin((n+1)/10.,(length-n)/22.));
}

// Each path samples a different recorded field at the same point on
// the unwrapped tape. The longitudinal projection is not a whole sample.
// Use four-point interpolation of both complex bands before detection.
typedef struct {
    const vhs_point *base;
    double weight[4],fm,chroma;
} path;

typedef struct { double i,q,u,v; } bands;

static unsigned paths(const dg_vhs_tape *t,const vhs_line *l,dg_vhs_trace *trace,
                      double gap,double switching,path side[2]) {
    double cross=trace->cross_um/vhs_pitch_um;
    double sn=.001*vhs_pitch_um/vhs_advance_mm;
    double shift=vhs_advance_mm*sqrt(1-sn*sn)/vhs_step_mm;
    double largest=0;
    unsigned count=0;
    int first=(int)floor(cross);
    for (int k=first;k<=first+1;++k) {
        if (!k) continue;
        double overlap=1-fabs(cross-k)/.96;
        if (overlap<=0) continue;
        double along=(double)(l->start-l->origin)+ACTIVE-k*shift;
        int64_t origin=(int64_t)l->origin+(int64_t)k*DG_PAL_FIELD;
        if (origin<0 || along<2 || along+W+2>DG_PAL_FIELD) continue;
        int64_t base=origin+(int64_t)floor(along);
        if ((uint64_t)base+W+2>t->count) continue;
        path *p=side+count++;
        p->base=t->point+base-1;
        double x=along-floor(along);
        p->weight[0]=-x*(x-1)*(x-2)/6;
        p->weight[1]=(x+1)*(x-1)*(x-2)/2;
        p->weight[2]=-(x+1)*x*(x-2)/2;
        p->weight[3]=(x+1)*x*(x-1)/6;
        // Adjacent tracks have opposite gap tilt. Integrate only over
        // the portion of the aperture which actually covers this track.
        dg_tape_head head={.spacing_um=gap,.width_um=.96*vhs_pitch_um*overlap,
                           .azimuth_deg=k%2 ? 12 : 0};
        p->fm=switching*overlap*dg_tape_head_response(&head,4400000./4850);
        p->chroma=switching*overlap*dg_tape_head_response(&head,626953.125/4850);
        trace->side_overlap+=overlap;
        if (overlap>largest) { largest=overlap; trace->side_delta=k; }
    }
    return count;
}

static bands pickup(const path *side,unsigned count,int j) {
    bands out={0};
    for (unsigned k=0;k<count;++k) {
        const path *p=side+k;
        bands a={0};
        for (int n=0;n<4;++n) {
            const vhs_point *x=p->base+j+n;
            double w=p->weight[n]/VHS_SCALE;
            a.i+=w*x->i; a.q+=w*x->q;
            a.u+=w*x->u; a.v+=w*x->v;
        }
        out.i+=p->fm*a.i; out.q+=p->fm*a.q;
        out.u+=p->chroma*a.u; out.v+=p->chroma*a.v;
    }
    return out;
}

// With the target head's rotation removed, the other head turns by
// 180 degrees in 2H. Delay the unfiltered input, never the average or
// the later dropout replacement. A missing sample invalidates its tap.
static void combine(chroma_line *delay,components *s,int j,int sign,dg_vhs_trace *trace) {
    double u=s->u[j],v=s->v[j];
    trace->chroma_in+=u*u+v*v;
    if (sign && sign==delay->sign[j]) {
        s->u[j]=.5*(u+delay->u[j]);
        s->v[j]=.5*(v+delay->v[j]);
        ++trace->comb_samples;
    }
    delay->sign[j]=(int8_t)sign;
    delay->u[j]=u;
    delay->v[j]=v;
    trace->chroma_out+=s->u[j]*s->u[j]+s->v[j]*s->v[j];
}

// Linear sampling uses i and (only for a noninteger position) i+1.
// The phase discriminator also uses the preceding RF sample.
static bool touched(double p,unsigned first,unsigned length,bool fm) {
    p=clip(p,0,W-1);
    return length && ceil(p)>=first && (unsigned)p<first+length+(unsigned)fm;
}

static bool damaged(const dg_vhs_trace *t,double p,bool fm) {
    return touched(p,t->first,t->length,fm) ||
           touched(p,t->scar_first,t->scar_length,fm);
}

// The affine read head maps each source interval to at most one run.
// Dilation by the postfilter may merge the runs.
static void extend(dg_vhs_range runs[2],unsigned j) {
    dg_vhs_range *r=&runs[runs[0].end && runs[0].end<j];
    if (!r->end) r->first=j;
    r->end=j+1;
}

static bool play_line(deck *d,const vhs_line *l) {
    bool worn=d->opt.profile!=DG_VHS_SP;
    bool tracking=d->opt.profile==DG_VHS_TRACKING;
    uint32_t track=(uint32_t)(l->origin/DG_PAL_FIELD);
    double instability=d->opt.instability;
    if (!d->seen || d->origin!=l->origin) {
        advance(d,track);
        if (instability) vertical_sync(d,l->origin);
    }
    if (!d->seen || d->origin!=l->origin || l->start-d->prior_start!=H) {
        d->rows=0;
        d->detector=(dg_rf_detector){0};
        d->jitter=0;
        memset(d->history,0,sizeof d->history);
        if (d->opt.chroma_2h) memset(d->comb,0,sizeof d->comb);
    }
    d->seen=true;
    d->origin=l->origin;
    d->prior_start=l->start;
    int left,right;
    pal625_window(l->number,&left,&right);

    unsigned row=(unsigned)dg_pal625_row(l->number-1)/2;
    uint32_t address=mix(track*625u+l->number);
    uint32_t rng=mix(address^mix(d->opt.player_seed));
    double head=l->field%2 ? 1 : -1;
    double until=(DG_PAL_FIELD-(l->start-l->origin))/(double)H;
    bool switching=until<=(instability ? d->head_end : 6.5);
    double t=(l->start-l->origin)/(double)DG_PAL_FIELD;
    double crease=instability*crease_at(&d->crease,t);
    double stall=instability*envelope(&d->stall,t);
    double fade=instability*envelope(&d->fade,t);
    uint32_t transport=mix(address^mix(d->opt.player_seed^0xba9f7d13u));

    // Across the slant track a path mismatch gradually changes the overlap.
    // The same loss influences RF, residual time error and colour recovery.
    d->flutter=.96*d->flutter+.24*noise(&rng);
    d->pressure=.94*d->pressure+.31*noise(&rng);
    double cross=tracking ? d->slip+(1.55+.09*d->skew)*row/288.+.02*head
                           +.024*d->flutter : 0;
    if (instability) {
        // Loss of capstan control changes speed, track overlap and skew
        // together. The servo coasts on after contact returns.
        d->servo+=.012*(stall-d->servo);
        d->azimuth=.985*d->azimuth+.18*noise(&transport);
        d->level=.93*d->level+.36*noise(&transport);
        cross+=d->servo*(.36+.71*t+.17*d->flutter)
              +instability*(.048*d->flutter+.06*d->wander);
    }
    cross+=d->opt.tracking_um/vhs_pitch_um;
    double overlap=clip(1-fabs(cross)/.96,0,1);
    double loss=1-overlap;
    double unlock=loss*loss*loss*loss;
    double gap=worn ? clip(.034+.034*d->pressure+.025*d->skew,0,.18) : .006;
    gap+=crease*.73+instability*clip(.024+.035*d->pressure+.016*d->wander,0,.15);
    // Relative RF at 4.4 MHz for a 4.85 m/s head. Gap is in micrometres.
    double contact=overlap*exp(-turn*gap*4.4/4.85);
    double sw=switching ? (worn ? clip(.65-.52*d->switch_error+.16*noise(&rng),.02,.9) : .45) : 1;
    contact*=sw;

    d->jitter=.75*d->jitter+noise(&rng)*(worn ? .49 : .14);
    double offset=d->jitter+(worn ? 2.7 : .45)*(d->drift+.45*d->flutter)
        +head*(worn ? d->head_error : .13*d->head_error)*exp(-(double)row/d->settling)
        +unlock*(12*d->flutter+24*noise(&rng));
    if (switching) offset+=d->switch_error*(head*(worn ? 40 : 10)+noise(&rng)*(worn ? 27 : 3));
    if (instability) {
        // Noise order v1: transport jitter then crease, even at zero gain.
        double jitter_noise=noise(&transport);
        double crease_noise=noise(&transport);
        offset+=instability*(4.5*d->wander+4*d->flutter+2*d->pressure+1.7*jitter_noise)
               +d->servo*(82*(t-.42)+26*d->skew)+crease*(53*d->flutter+28*crease_noise);
        if (switching) offset+=instability*(48*d->pressure+41*noise(&transport));
    }
    dg_vhs_trace trace={.start=l->start,.offset=offset,.contact=contact,.switching=switching,
        .crease=crease,.slip=stall,.fade=fade,.sync_gain=1,.burst_gain=1,
        .track=track,.cross_um=cross*vhs_pitch_um,.overlap=overlap};
    scan(&trace,&d->opt.scar,l->origin,left,right);
    if (instability) porch(d,&trace,l,&transport);
    uint32_t tape=0;
    if (d->damage_rate>0) tape=damage(&trace,track,row,d->opt.tape_seed,d->damage_rate,left,right);
    else if (d->tape->map==MAP_WORN) tape=defect(&trace,track,row,d->opt.tape_seed,left,right);

    double delay=worn ? 8+1.8*d->drift+5*loss : 3;
    double phase=radians_mhz*.626953125*.35*offset+(worn ? .052 : .018)*noise(&rng);
    phase+=.9*unlock*noise(&rng);
    delay+=instability*(3.2*d->azimuth+2.5*d->flutter)+10*stall;
    phase+=instability*.18*d->azimuth+fade*d->skew;
    double co=cos(phase),si=sin(phase);
    // Shared gain for the RF and colour preamps. Preserve short-range
    // correlation of the black level across scans within a pass.
    double floor_gain=clip(1+.38*d->noise_floor+.14*d->pressure,.4,1.9);
    double sigma=(worn ? .021 : .008)*floor_gain;
    d->line_level=.83*d->line_level+.56*noise(&rng);
    double u_noise=0,v_noise=0,level=(worn ? .005 : .001)*d->line_level*floor_gain;
    // Noise order v1: always consume both draws, including locked playback.
    double base_noise=noise(&rng);
    double unlock_noise=noise(&rng);
    double slope=(worn ? 1.3 : .35)*base_noise+unlock*25*unlock_noise;
    slope+=instability*(d->speed*210+2.1*d->flutter)+stall*33*d->pressure;
    trace.slope=slope;
    trace.colour_delay=delay;
    level+=instability*(.012*d->level+.007*d->wander);
    double *out=d->output+l->start+ACTIVE;
    components *s=&d->signal,*past=d->history+d->rows%2;
    const vhs_point *points=d->tape->point+l->start+ACTIVE;
    path side[2];
    unsigned neighbours=paths(d->tape,l,&trace,gap,sw,side);
    bands prior=pickup(side,neighbours,-1);
    d->prior_i=contact*points[-1].i/VHS_SCALE+prior.i;
    d->prior_q=contact*points[-1].q/VHS_SCALE+prior.q;
    double roughness=0,playback=0;
    // The interfering carrier in a gap was previously restarted with the
    // same phase at the left of every scan. Vary it per physical patch.
    double spur_mhz=(tape&8) ? 4.88 : 3.96;
    double spur_phase=0;
    if (trace.length && d->tape->map==MAP_CLUSTERED) {
        uint32_t key=mix(tape^0x835f4bc1u);
        spur_mhz+=.11*noise(&key);
        spur_phase=12*noise(&key);
    }
    double main_energy=0,side_energy=0,mixed_energy=0,chroma_energy=0;
    if (d->opt.detect_rf) trace.rf_min=INFINITY;
    for (int j=0;j<W;++j) {
        double depth=depth_at((unsigned)j,trace.first,trace.length);
        if (trace.scar_length)
            depth=fmax(depth,depth_at((unsigned)j,trace.scar_first,trace.scar_length));
        roughness=.982*roughness+.19*noise(&rng);
        double attenuation=1-.999*depth;
        double envelope=clip(contact+overlap*(.028+unlock*.17)*roughness,0,1)*attenuation;
        double spur=0;
        if (depth>0 && (tape&16) && (unsigned)j>=trace.first && (unsigned)j<trace.first+trace.length)
            spur=spur_mhz*j+spur_phase;

        bands other=pickup(side,neighbours,j);
        double ai=envelope*points[j].i/VHS_SCALE,aq=envelope*points[j].q/VHS_SCALE;
        double bi=attenuation*other.i,bq=attenuation*other.q;
        double i=ai+bi,q=aq+bq;
        if (j>=left && j<right) {
            main_energy+=ai*ai+aq*aq;
            side_energy+=bi*bi+bq*bq;
            mixed_energy+=i*i+q*q;
            chroma_energy+=attenuation*attenuation*(other.u*other.u+other.v*other.v);
        }
        double rf=d->opt.detect_rf ? 0 : sqrt(i*i+q*q);
        preamp(&i,&q,sigma,spur,&rng);
        if (d->opt.detect_rf) {
            rf=sqrt(i*i+q*q);
            if (j>=left && j<right) observe_rf(&d->detector,&trace,(unsigned)j,rf);
        }
        double demod=fm_read(d,i,q);
        if (!j || j==left) playback=demod;
        s->y[j]=(demod+.85*playback)/1.85;
        playback+=.16*(s->y[j]-playback);

        // Restore the target head's low carrier. The other track has a
        // different line rotation and is still present after this operation.
        double angle=vhs_phase(l->start+ACTIVE+j,l);
        double c=cos(angle),b=sin(angle);
        double u=envelope*points[j].u/VHS_SCALE+attenuation*other.u;
        double v=envelope*points[j].v/VHS_SCALE+attenuation*other.v;
        rf=fmin(1,rf);
        double agc=1/fmax(.20,rf);
        double gate=clip((rf-.025)/.12,0,1);
        double gain=gate*(worn ? .90 : .97)*agc;
        double hiss=(worn ? .0027 : .0011)*agc*floor_gain;
        if (instability) {
            hiss+=.004*instability*agc;
            gain*=clip(1-.52*fade-.15*stall,0,1);
            s->y[j]+=instability*(.018*noise(&transport)+.018*roughness);
        }
        u_noise=.965*u_noise+hiss*noise(&rng);
        v_noise=.965*v_noise+hiss*noise(&rng);
        s->u[j]=gain*(c*u+b*v)+gate*u_noise;
        s->v[j]=gain*(c*v-b*u)+gate*v_noise;
        if (d->opt.chroma_2h && j>=left && j<right) {
            int sign=depth==0 && gate==1 ? l->sign : 0;
            combine(&d->comb[d->rows%2],s,j,sign,&trace);
        }
    }
    double n=right-left;
    trace.rf_rms=sqrt(trace.rf_rms/n);
    trace.main_rf=sqrt(main_energy/n);
    trace.side_rf=sqrt(side_energy/n);
    trace.mixed_rf=sqrt(mixed_energy/n);
    trace.side_chroma=sqrt(chroma_energy/n);
    if (d->opt.chroma_2h) {
        trace.chroma_in=sqrt(trace.chroma_in/n);
        trace.chroma_out=sqrt(trace.chroma_out/n);
    }

    // Residual time-base error is a displacement of the recovered signal.
    // It cannot change the waveform already recorded by another machine.
    bool truth=d->opt.truth && (trace.length || trace.scar_length);
    // Prefix sums give the support of the centred FIR in constant time.
    unsigned affected[W+1]={0};
    bool chroma_mask[W];
    double carrier=l->burst_rad-l->sign*turn*3/8;
    for (int j=0;j<W;++j) {
        double p=j-offset-slope*(j/(double)W-.5);
        if (truth) {
            bool valid=!(instability && (p<0 || p>W-1));
            affected[j+1]=affected[j]+(valid && damaged(&trace,p,true));
            chroma_mask[j]=damaged(&trace,p-delay,false);
        }
        double u=sample(s->u,p-delay),v=sample(s->v,p-delay);
        d->readout.y[j]=level+(instability && (p<0 || p>W-1) ? 0 : sample(s->y,p));
        d->readout.u[j]=co*u-si*v;
        d->readout.v[j]=si*u+co*v;
        double a=carrier+radians_mhz*4.43361875*(ACTIVE+j);
        d->sn[j]=l->sign ? sin(a) : 0;
        d->cs[j]=l->sign*cos(a);
    }
    // Limit demodulator noise before putting PAL chroma back on the wire.
    pal625_filter(d->readout.y,d->post,d->scratch,RADIUS,false);
    int old_left=0,old_right=0;
    if (d->rows>=2) pal625_window(l->number-2,&old_left,&old_right);
    for (int j=left;j<right;++j) {
        bool missing=((unsigned)j>=trace.first && (unsigned)j<trace.first+trace.length) ||
                     ((unsigned)j>=trace.scar_first && (unsigned)j<trace.scar_first+trace.scar_length);
        double y=d->readout.y[j],a=d->readout.u[j],b=d->readout.v[j];
        if (j>=old_left && j<old_right) {
            if (truth) {
                int lo=j<RADIUS ? 0 : j-RADIUS;
                int hi=j+RADIUS<W ? j+RADIUS+1 : W;
                bool replace_y=affected[hi]!=affected[lo];
                if (replace_y) {
                    y=past->y[j];
                    extend(trace.replaced_y,j);
                }
                if (chroma_mask[j]) {
                    a=past->u[j]; b=past->v[j];
                    extend(trace.replaced_c,j);
                }
                if (replace_y || chroma_mask[j]) ++trace.replaced;
            } else if (missing && d->opt.compensate) {
                y=past->y[j]; a=past->u[j]; b=past->v[j];
                ++trace.replaced;
            }
        }
        past->y[j]=y;
        past->u[j]=a;
        past->v[j]=b;
        out[j]=(float)(y+a*d->sn[j]+b*d->cs[j]);
    }
    ++d->rows;
    return !d->probe || d->probe(d->context,&trace);
}

bool dg_vhs_replay(const dg_vhs_tape *t,double *output,size_t count,
                   const dg_vhs_options *o,dg_vhs_probe probe,void *context) {
    if (!t || !output || !o || (o->truth && o->compensate) || count!=t->count ||
        o->profile<DG_VHS_SP || o->profile>DG_VHS_TRACKING ||
        !(o->instability>=0 && o->instability<=2) ||
        !(o->event_rate>=0 && o->event_rate<=12) || !(fabs(o->tracking_um)<=49)) return false;
    deck *d=calloc(1,sizeof(*d));
    if (!d) return false;
    d->tape=t;
    d->output=output;
    d->opt=*o;
    d->opt.tape_seed=t->seed;
    d->opt.scar=t->scar;
    d->opt.dropouts=t->map==MAP_CUSTOM || t->map==MAP_CLUSTERED ? t->dropouts : 0;
    d->probe=probe;
    d->context=context;
    vhs_lowpass(d->post,3.0);

    // Restore only the reference blanking, including the two half lines.
    size_t pos=0,blank=0;
    for (size_t i=0;i<t->lines;++i) {
        const vhs_line *l=t->line+i;
        int left,right;
        pal625_window(l->number,&left,&right);
        while (pos<l->start+ACTIVE+left) output[pos++]=t->blank[blank++];
        pos=(size_t)l->start+ACTIVE+right;
    }
    while (pos<count) output[pos++]=t->blank[blank++];
    bool ok=true;
    for (size_t i=0;i<t->lines && ok;++i) ok=play_line(d,t->line+i);
    free(d);
    return ok;
}

bool dg_vhs_play(const double *input,double *output,size_t count,
                 const dg_vhs_options *o,dg_vhs_probe probe,void *context) {
    if (!output) return false;
    dg_vhs_tape *t=dg_vhs_record(input,count,o);
    if (!t) return false;
    bool ok=dg_vhs_replay(t,output,count,o,probe,context);
    dg_vhs_destroy(t);
    return ok;
}
