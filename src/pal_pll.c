#include "pal625.h"

#include <math.h>

enum { H=DG_PAL_H };
static const double tau=6.2831853071795864769;

static double limit(double x,double bound) {
    return fmax(-bound,fmin(bound,x));
}

// A field starts at the first of five broad pulses. Its phase detector
// needs neither a subsequent H edge nor a PAL colour-field identifier.
static void vertical_reference(vertical_pll *v,double t) {
    if (!v->initialized) {
        v->origin=t;
        v->initialized=true;
    } else {
        double dt=t-v->observed;
        if (dt<.75*DG_PAL_FIELD) return;
        v->error=remainder(t-v->origin,v->period);
        v->origin=t-.45*v->error;
        // Limit integral wind-up while recovering from a large roll.
        double adjust=.09*limit(v->error,.045*DG_PAL_FIELD);
        v->period=v->base+limit(v->period-v->base+adjust,.03*DG_PAL_FIELD);
    }
    v->observed=t;
    v->deadline=t+1.045*DG_PAL_FIELD;
    v->present=true;
    if (fabs(v->error)>H) v->locked=false;
    if (fabs(v->error)>H*.25) v->good=0;
    else if (v->good<2 && ++v->good==2) v->locked=true;
}

static void vertical_sweep(vertical_pll *v,double t,double lines,dg_pal_line *l) {
    if (!v->initialized) return;
    if (t>=v->deadline) {
        v->present=v->locked=false;
        v->good=0;
        // Advance on the old slope before allowing the filter to leak.
        v->origin+=v->period;
        v->period+=.18*(v->base-v->period);
        v->deadline+=DG_PAL_FIELD;
    }
    l->v_sync=v->present;
    l->v_locked=v->locked;
    l->v_phase=v->present ? v->error : 0;
    // Refer both times to the same field. During holdover there is
    // only a prediction. The first group seeds the oscillator.
    l->v_predict=v->present ? v->observed-v->error : v->origin;
    l->v_edge=v->present ? v->observed : 0;
    l->v_period=v->period;
    // The raster advances 625 row pitches in one field. The line counter
    // labels the video, whereas the independent oscillator places the beam.
    l->v_error=remainder(625*(t-v->origin)/v->period-2*lines,625);
}

// Oscillator state is in laboratory radians and samples. Account for the
// actual time between gates, including phase corrections of the H loop.
double pal_pll_colour(pal_pll *p,dg_pal_line *l,double omega,double centre,double *step) {
    colour_pll *c=&p->colour;
    double t=p->start+centre*p->period/H;
    double reference=l->burst_rad+omega*centre-l->sign*3*tau/8;
    double dt=t-c->time;
    if (c->initialized) c->phase=remainder(c->phase+c->rate*dt,tau);
    c->time=t;
    l->c_sync=l->sign!=0;
    l->c_phase=0;
    l->c_predict=c->phase;
    l->c_reference=0;
    if (l->c_sync) {
        if (!c->initialized) {
            c->phase=remainder(reference,tau);
            c->initialized=true;
        }
        l->c_predict=c->phase;
        l->c_reference=remainder(reference,tau);
        double error=remainder(reference-c->phase,tau);
        l->c_phase=error;
        c->missed=0;
        c->phase=remainder(c->phase+.22*error,tau);
        c->rate=c->base+limit(c->rate-c->base+.014*error/H,.003*omega);
        if (fabs(error)>.65) c->locked=false;
        if (fabs(error)>.12) c->good=0;
        else if (c->good<8 && ++c->good==8) c->locked=true;
    } else {
        c->good=0;
        // PAL suppresses the burst for several lines at each field change.
        if (c->missed<15) ++c->missed;
        if (c->missed>14) {
            c->locked=false;
            c->rate+=.012*(c->base-c->rate);
        }
    }
    l->c_locked=c->locked;
    l->c_hz=c->rate*DG_PAL_RATE/tau;
    *step=c->rate*p->period/H;
    return c->phase-centre*(*step);
}

// Sync separator. Measure vertical cadence independently of the horizontal
// oscillator. A half-line is allowed to move by a few ADC ticks.
void pal_pll_pulse(pal_pll *p,double start,double width) {
    bool h=fabs(width-113)<=8;
    bool broad=fabs(width-655)<=8,eq=fabs(width-56)<=6;
    bool adjacent=fabs(start-p->last-H/2)<=6;
    if (p->pulses==10 && h) {
        double dt=start-p->group;
        if (fabs(dt-5*H)<32 || fabs(dt-5.5*H)<32) {
            p->first_h=start;
            p->new_group=true;
        }
        p->pulses=0;
    } else if (adjacent && p->pulses && p->pulses<10 &&
               (p->pulses<5 ? broad : eq)) {
        ++p->pulses;
    } else {
        p->pulses=broad ? 1 : 0;
        if (broad) p->group=start;
    }
    if (p->pulses==5) vertical_reference(&p->frame,p->group);
    p->last=start;
    if (!h) return;
    if (!p->running) {
        p->start=fmax(0,start);
        p->running=true;
        p->edge=-2*H;
    }
    p->prior=p->edge;
    p->edge=start;
}

static double phase_error(const pal_pll *p) {
    double a=p->prior-p->start,b=p->edge-p->start;
    return fabs(a)<fabs(b) ? a : b;
}

// Second-order digital loop. The phase detector sees the closest qualified
// edge in a one-cycle aperture. Only update the NEXT sweep: all samples in
// this sweep were taken with the previous oscillator settings.
static void discipline(pal_pll *p,dg_pal_line *l) {
    double error=phase_error(p);
    l->h_sync=fabs(error)<=p->period*.5;
    l->h_predict=p->start;
    l->h_edge=l->h_sync ? p->start+error : 0;
    l->h_period=p->period;
    l->h_phase=l->h_sync ? error : 0;
    double correction=0;
    if (l->h_sync) {
        p->missed=0;
        // Limit phase slew during pull-in. Freeze the integrator far from
        // lock so a cycle slip cannot wind the frequency control to a rail.
        correction=limit(.075*error,4);
        if (fabs(error)<32)
            p->integral=limit(p->integral+.0018*error,6);
        if (fabs(error)>8) p->locked=false;
        if (fabs(error)>1.5) p->good=0;
        else if (p->good<8 && ++p->good==8) p->locked=true;
    } else {
        p->good=0;
        // Coast through equalising and broad pulses. With prolonged loss
        // the loop filter discharges towards the local oscillator.
        if (p->missed<13) ++p->missed;
        if (p->missed>12) {
            p->locked=false;
            p->integral*=.985;
        }
    }
    l->h_locked=p->locked;
    p->period=p->free_period+p->integral;
    p->start+=p->period+correction;
}

void pal_pll_line(pal_pll *p,dg_pal_line *l,double omega) {
    field_clock *v=&p->field;
    l->number=l->field=0;
    l->origin=0;
    l->phase_rad=0;
    if (p->number) {
        p->number=p->number%625+1;
        if (p->number==1 || p->number==314) {
            p->parity_sync=false;
            v->second=p->number==314;
            v->origin=(uint64_t)round(p->start-(v->second ? .5*p->period : 0));
            if (v->field) v->field=v->field%8+1;
            v->phase=remainder(v->phase+3*acos(-1.)/4,2*acos(-1.));
        }
    }
    if (p->new_group && p->start>=p->first_h-.5*p->period) {
        p->new_group=false;
        p->parity_sync=true;
        v->second=p->first_h-p->group>5.25*H;
        p->number=v->second ? 319 : 6;
        v->origin=(uint64_t)round(fmax(0,p->group));
        // Preserve an acquired colour sequence through a damaged burst.
        if (v->field && (v->field%2==0)!=v->second) v->field=0;
    }
    double lines=v->second ? p->number-313.5 : p->number-1.;
    vertical_sweep(&p->frame,p->start,lines,l);
    if (p->number) {
        // Burst phase is measured relative to the NCO. Refer it back to
        // the measured leading edge for colour-field identification.
        double edge=phase_error(p);
        double offset=fabs(edge)<32 ? edge*H/p->period : 0;
        pal625_identify(v,l,p->number,omega*(H*lines-offset));
        l->parity_sync=p->parity_sync;
        l->field_id=v->field!=0;
        // A monochrome start still has a usable raster. Keep provisional
        // parity until a burst identifies the eight-field sequence.
        if (!l->field) {
            l->field=v->second ? 2 : 1;
            l->origin=v->origin;
            l->number=p->number;
        }
    }
    discipline(p,l);
}
