#include "degraded/vhs.h"
#include "pal625.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// VHS playback study. The recording and playback paths meet at an analytic
// FM carrier and two baseband colour envelopes. The reference transport
// regenerates sync ideally. An unstable transport also damages blanking.
enum { W=DG_PAL_WIDTH, H=DG_PAL_H, ACTIVE=252, RADIUS=48 };
static const double turn=6.283185307179586;
static const double radians_mhz=6.283185307179586/24;

typedef struct { double y[W],u[W],v[W]; } components;
typedef struct {
    double age,span,strength,centre,velocity,width;
} incident;

typedef struct {
    const double *input;
    double *output;
    dg_vhs_options opt;
    dg_vhs_probe probe;
    void *context;
    components signal, readout, history[2];
    double luma[2*RADIUS+1],color[2*RADIUS+1],post[2*RADIUS+1],scratch[W+2*RADIUS];
    double sn[W],cs[W],fm,prior_i,prior_q,jitter;
    double drift,speed,slip,skew,flutter,pressure;
    incident crease,stall,fade;
    double wander,azimuth,level,servo,head_end;
    uint64_t prior_start,origin,end;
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
    e->span=duration*(1+.65*noise(&rng));
    e->strength=.98+.30*noise(&rng);
    e->centre=.50+.40*noise(&rng);
    e->velocity=.92*noise(&rng);
    e->width=.075+.055*noise(&rng);
}

static double envelope(const incident *e,double t) {
    double age=e->age+t;
    if (age<=0 || age>=e->span) return 0;
    double u=age/e->span;
    return e->strength*fmin(1,fmin(6*u,2.8*(1-u)));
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
static void lowpass(double *h,double mhz) {
    double sum=0;
    for (int i=-RADIUS;i<=RADIUS;++i) {
        double x=radians_mhz*mhz*i;
        h[i+RADIUS]=(i ? sin(x)/x : 1)*(.54+.46*cos(turn*i/(2*RADIUS)));
        sum+=h[i+RADIUS];
    }
    for (int i=0;i<=2*RADIUS;++i) h[i]/=sum;
}

static void separate(deck *d,const dg_pal_line *l,int left,int right) {
    const double *input=d->input+l->start+ACTIVE;
    components *s=&d->signal;
    double phase=l->burst_rad-l->sign*turn*3/8;
    for (int j=0;j<W;++j) {
        double p=phase+radians_mhz*4.43361875*(ACTIVE+j);
        d->sn[j]=l->sign ? sin(p) : 0;
        d->cs[j]=l->sign*cos(p);
        double x=j>=left && j<right ? input[j] : 0;
        s->y[j]=x;
        s->u[j]=2*x*d->sn[j];
        s->v[j]=2*x*d->cs[j];
    }
    pal625_filter(s->y,d->luma,d->scratch,RADIUS,true);
    pal625_filter(s->u,d->color,d->scratch,RADIUS,true);
    pal625_filter(s->v,d->color,d->scratch,RADIUS,true);
}

// Quadrature phase discriminator. Contact loss lowers the carrier, not
// picture brightness. In a deep dropout the limiter follows a competing
// tone or loses lock to noise. Both are deliberately controllable scenarios.
static double fm_read(deck *d,double y,double envelope,double spur,uint32_t *rng) {
    d->fm+=radians_mhz*(4.1+clip(y,-.3,.8));
    if (d->fm>=turn) d->fm-=turn;
    double sigma=d->opt.profile==DG_VHS_SP ? .008 : .021;
    double i=envelope*cos(d->fm)+sigma*noise(rng);
    double q=envelope*sin(d->fm)+sigma*noise(rng);
    if (spur!=0) {
        double a=radians_mhz*spur;
        i+=.10*cos(a);
        q+=.10*sin(a);
    }
    double delta=atan2(q*d->prior_i-i*d->prior_q,i*d->prior_i+q*d->prior_q);
    d->prior_i=i; d->prior_q=q;
    return clip(delta/radians_mhz-4.1,-.12,.86);
}

// One track per field. A slipping transport accumulates a transverse
// offset, in track pitches. The opposite head azimuth recurs every two
// pitches. These are illustrative dynamics, not a calibrated servo.
static void advance(deck *d,uint32_t track) {
    uint32_t rng=mix(track^d->opt.player_seed^0x82ada27bu);
    d->speed=.94*d->speed+.008*noise(&rng);
    d->slip=remainder(d->slip+.012+d->speed,2);
    d->drift=.89*d->drift+.42*noise(&rng);
    d->skew=.72*d->skew+.55*noise(&rng);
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
        d->output[origin+i]=(float)(gain*d->input[origin+i]);
}

// Emit impaired composite sync and burst, upstream of the TV. The colour
// reference can lose amplitude and rotate independently of active chroma.
static void porch(deck *d,dg_vhs_trace *t,const dg_pal_line *l,uint32_t *rng) {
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
static uint32_t damage(dg_vhs_trace *t,uint32_t track,unsigned row,const dg_vhs_options *opt,
                       int left,int right) {
    uint32_t address=track*288u+row;
    uint32_t seed=mix(opt->tape_seed^0x727eff41u);
    for (unsigned age=0;age<=row && age<7;++age) {
        uint32_t spot=mix((address-age)^seed);
        if (spot>=opt->dropouts*(4294967296./288)) continue;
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
    const double step=4850./DG_PAL_RATE,advance=23.39/50;
    const double sn=.049/advance,cs=sqrt(1-sn*sn);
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

static bool play_line(void *context,const dg_pal_line *l) {
    deck *d=context;
    if (!l->field || dg_pal625_row(l->number-1)<0) return true;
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
        d->jitter=0;
        memset(d->history,0,sizeof d->history);
    }
    d->seen=true;
    d->origin=l->origin;
    d->prior_start=l->start;
    int left,right;
    pal625_window(l->number,&left,&right);
    separate(d,l,left,right);

    unsigned row=(unsigned)dg_pal625_row(l->number-1)/2;
    uint32_t address=mix(track*625u+l->number);
    uint32_t rng=mix(address^d->opt.player_seed);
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
    cross+=d->opt.tracking_um/49;
    double overlap=clip(1-fabs(remainder(cross,2))/.96,0,1);
    double loss=1-overlap;
    double unlock=loss*loss*loss*loss;
    double gap=worn ? clip(.034+.034*d->pressure+.025*d->skew,0,.18) : .006;
    gap+=crease*.73+instability*clip(.024+.035*d->pressure+.016*d->wander,0,.15);
    // Relative RF at 4.4 MHz for a 4.85 m/s head. Gap is in micrometres.
    double contact=overlap*exp(-turn*gap*4.4/4.85);
    if (switching) contact*=worn ? .18+.16*noise(&rng) : .45;

    d->jitter=.75*d->jitter+noise(&rng)*(worn ? .49 : .14);
    double offset=d->jitter+(worn ? 2.7 : .45)*(d->drift+.45*d->flutter)
        +head*(worn ? 24+7*d->skew : 3)*exp(-(double)row/10.)
        +unlock*(12*d->flutter+24*noise(&rng));
    if (switching) offset+=head*(worn ? 40 : 10)+noise(&rng)*(worn ? 27 : 3);
    if (instability) {
        offset+=instability*(4.5*d->wander+4*d->flutter+2*d->pressure+1.7*noise(&transport))
               +d->servo*(82*(t-.42)+26*d->skew)+crease*(53*d->flutter+28*noise(&transport));
        if (switching) offset+=instability*(48*d->pressure+41*noise(&transport));
    }
    dg_vhs_trace trace={.start=l->start,.offset=offset,.contact=contact,.switching=switching,
        .crease=crease,.slip=stall,.fade=fade,.sync_gain=1,.burst_gain=1,
        .track=track,.cross_um=cross*49,.overlap=overlap};
    scan(&trace,&d->opt.scar,l->origin,left,right);
    if (instability) porch(d,&trace,l,&transport);
    uint32_t tape=0;
    if (d->opt.custom_dropouts) tape=damage(&trace,track,row,&d->opt,left,right);
    else if (worn) tape=defect(&trace,track,row,d->opt.tape_seed,left,right);

    double delay=worn ? 8+1.8*d->drift+5*loss : 3;
    double phase=radians_mhz*.626953125*.35*offset+(worn ? .052 : .018)*noise(&rng);
    phase+=.9*unlock*noise(&rng);
    delay+=instability*(3.2*d->azimuth+2.5*d->flutter)+10*stall;
    phase+=instability*.18*d->azimuth+fade*d->skew;
    double co=cos(phase),si=sin(phase);
    double u_noise=0,v_noise=0,level=(worn ? .005 : .001)*noise(&rng);
    double slope=(worn ? 1.3 : .35)*noise(&rng)+unlock*25*noise(&rng);
    slope+=instability*(d->speed*210+2.1*d->flutter)+stall*33*d->pressure;
    level+=instability*(.012*d->level+.007*d->wander);
    double *out=d->output+l->start+ACTIVE;
    components *s=&d->signal,*past=d->history+d->rows%2;
    // Advance through the intervening sync and porch samples at their
    // instantaneous FM frequency, even across field boundaries.
    for (uint64_t n=d->end;n<l->start+ACTIVE;++n) {
        d->fm+=radians_mhz*(4.1+clip(d->input[n],-.3,.8));
        if (d->fm>=turn) d->fm-=turn;
    }
    d->prior_i=cos(d->fm); d->prior_q=sin(d->fm);
    d->end=l->start+ACTIVE+W;
    double roughness=0,record=0,playback=0;
    for (int j=0;j<W;++j) {
        double p=j-offset-slope*(j/(double)W-.5);
        double depth=depth_at((unsigned)j,trace.first,trace.length);
        if (trace.scar_length)
            depth=fmax(depth,depth_at((unsigned)j,trace.scar_first,trace.scar_length));
        roughness=.982*roughness+.19*noise(&rng);
        double envelope=clip(contact+(.028+unlock*.17)*roughness,.001,1);
        double spur=0;
        if (depth>0) {
            envelope*=1-.999*depth;
            // Some gaps capture a weaker carrier, others only expose noise.
            if ((tape&16) && (unsigned)j>=trace.first && (unsigned)j<trace.first+trace.length)
                spur=(tape&8 ? 4.88 : 3.96)*j;
        }

        // Matched high shelf and inverse. Limiting in the FM channel
        // makes recovery depend on edge amplitude and the preceding signal.
        double y=instability && (p<0 || p>W-1) ? 0 : sample(s->y,p);
        if (!j) record=playback=y;
        double drive=y+.85*(y-record);
        record+=.16*(y-record);
        double demod=fm_read(d,drive,envelope,spur,&rng);
        y=(demod+.85*playback)/1.85;
        playback+=.16*(y-playback);

        // Finite colour gain recovery. When RF is very weak the colour
        // channel closes, after amplifying noise at intermediate levels.
        double u=sample(s->u,p-delay),v=sample(s->v,p-delay);
        double agc=1/fmax(.20,envelope);
        double gate=clip((envelope-.025)/.12,0,1);
        double gain=gate*(worn ? .90 : .97)*envelope*agc;
        double hiss=(worn ? .0027 : .0011)*agc;
        if (instability) {
            hiss+=.004*instability*agc;
            gain*=clip(1-.52*fade-.15*stall,0,1);
            y+=instability*(.018*noise(&transport)+.018*roughness);
        }
        u_noise=.965*u_noise+hiss*noise(&rng);
        v_noise=.965*v_noise+hiss*noise(&rng);
        d->readout.y[j]=y+level;
        d->readout.u[j]=gain*(co*u-si*v)+gate*u_noise;
        d->readout.v[j]=gain*(si*u+co*v)+gate*v_noise;
    }
    // Limit demodulator noise before putting PAL chroma back on the wire.
    pal625_filter(d->readout.y,d->post,d->scratch,RADIUS,false);
    int old_left=0,old_right=0;
    if (d->rows>=2) pal625_window(l->number-2,&old_left,&old_right);
    for (int j=left;j<right;++j) {
        bool missing=((unsigned)j>=trace.first && (unsigned)j<trace.first+trace.length) ||
                     ((unsigned)j>=trace.scar_first && (unsigned)j<trace.scar_first+trace.scar_length);
        double y=d->readout.y[j],a=d->readout.u[j],b=d->readout.v[j];
        if (missing && d->opt.compensate && j>=old_left && j<old_right) {
            y=past->y[j]; a=past->u[j]; b=past->v[j];
            ++trace.replaced;
        }
        past->y[j]=y;
        past->u[j]=a;
        past->v[j]=b;
        out[j]=(float)(y+a*d->sn[j]+b*d->cs[j]);
    }
    ++d->rows;
    return !d->probe || d->probe(d->context,&trace);
}

bool dg_vhs_play(const double *input,double *output,size_t count,
                 const dg_vhs_options *options,dg_vhs_probe probe,void *context) {
    if (!input || !output || !options || !count || count>SIZE_MAX/sizeof(double) ||
        options->profile<DG_VHS_SP || options->profile>DG_VHS_TRACKING ||
        !(options->instability>=0 && options->instability<=2) ||
        !(options->event_rate>=0 && options->event_rate<=12)) return false;
    if (options->custom_dropouts && !(options->dropouts>=0 && options->dropouts<=10)) return false;
    const dg_vhs_scar *scar=&options->scar;
    if (!(fabs(options->tracking_um)<=49 && scar->radius_mm>=0 && scar->radius_mm<=12.65 &&
          isfinite(scar->x_mm) && scar->x_mm>=0 && scar->y_mm>=0 && scar->y_mm<=12.65)) return false;
    for (size_t n=0;n<count;++n)
        if (!isfinite(input[n]) || fabs(input[n])>FLT_MAX) return false;
    deck *d=calloc(1,sizeof(*d));
    if (!d) return false;
    d->input=input;
    d->output=output;
    d->opt=*options;
    d->probe=probe;
    d->context=context;
    lowpass(d->post,3.0);
    lowpass(d->luma,options->profile==DG_VHS_SP ? 2.95 : 2.28);
    lowpass(d->color,options->profile==DG_VHS_SP ? .48 : .32);
    for (size_t n=0;n<count;++n) output[n]=(float)input[n];
    dg_pal_receiver *rx=dg_pal_receiver_create(0);
    bool ok=dg_pal_decode(rx,input,input,count,play_line,d) && d->seen;
    dg_pal_receiver_destroy(rx);
    free(d);
    return ok;
}
