#include "frontend.h"

#include <math.h>

bool pal_driver_init(pal_driver *tx,double rise_ns,double termination) {
    if (!(rise_ns>=20 && rise_ns<=500 && termination>=10 && termination<=10000)) return false;
    *tx=(pal_driver){.factor=2*termination/(75+termination),
                     .alpha=-expm1(-log(9)/(rise_ns*1e-9*DG_PAL_RATE))};
    return true;
}

double pal_drive(pal_driver *tx,double sample) {
    tx->voltage+=tx->alpha*(tx->factor*sample-tx->voltage);
    return tx->voltage;
}

void pal_input_init(pal_input *in,pal_pulse_sink report,void *context) {
    *in=(pal_input){.gain=1,.alpha=-expm1(-1./(.010*DG_PAL_RATE)),
                    .report=report,.context=context};
}

// Bootstrap from a short buffered prefix of the observed signal. Ignore
// filter startup, find the lowest sustained sync level and an adjacent
// blanking plateau. No assumptions about the first sample's line or parity.
void pal_input_acquire(pal_input *in) {
    double floor_v=INFINITY;
    for (unsigned i=64;i+16<=in->buffered;i+=16) {
        double sum=0;
        for (unsigned k=0;k<16;++k) sum+=in->sync[i+k];
        floor_v=fmin(floor_v,sum/16);
    }
    unsigned run=0;
    for (unsigned i=64;i+16<in->buffered;++i) {
        if (in->sync[i]<floor_v+.024) { ++run; continue; }
        if (run>=20) {
            double blank=0;
            for (unsigned k=9;k<=16;++k) blank+=in->video[i+k]/8;
            if (blank-floor_v>=.055 && blank-floor_v<=1.2) {
                in->black=blank;
                in->gain=.30/(blank-floor_v);
                break;
            }
        }
        run=0;
    }
    in->ready=true;
}

static void clamp_gate(pal_input *in,double v) {
    // The porch window follows an observed H trailing edge. Skip burst.
    if (!in->gate) return;
    if (in->gate<=16) in->porch+=v/16;
    if (--in->gate) return;
    double range=in->porch-in->tip;
    if (range>=.055 && range<=1.2) {
        in->black+=.75*(in->porch-in->black);
        in->gain+=.125*(.30/range-in->gain);
    }
}

bool pal_input_sample(pal_input *in,double video,double sync,double *restored,pal_pulse *event) {
    uint64_t n=in->position++;
    double v=video-in->dc;
    double x=(sync-in->dc-in->black)*in->gain;
    in->dc+=in->alpha*v;
    clamp_gate(in,v);
    *restored=(v-in->black)*in->gain;
    if (in->low && in->age<40 && ++in->age>20) in->tip+=v/20;

    // Time the midpoint but commit only after clearing the Schmitt band.
    // A touch, a flat segment and a retreat within the band do not switch.
    const double threshold=-.15,hysteresis=.012;
    // Estimate the relative delay of the sync branch from the two
    // measured voltages. The video ring addresses sample centres, while
    // the RC voltages are timestamped at the end of the interval.
    if (in->prior_video>=threshold && *restored<threshold) {
        in->video_edge=n+(threshold-in->prior_video)/(*restored-in->prior_video)-.5;
        in->have_video_edge=true;
    }
    in->prior_video=*restored;
    double prior=in->previous;
    in->previous=x;
    double sign=in->low ? 1 : -1;
    if (sign*(x-threshold)<=0) { in->pending=false; return false; }
    if (!in->pending && sign*(prior-threshold)<=0 && sign*(x-prior)>0) {
        in->candidate=n+(threshold-prior)/(x-prior);
        in->slope=fabs(x-prior);
        in->pending=true;
    }
    if (!in->pending || sign*(x-threshold)<hysteresis) return false;
    in->pending=false;
    in->low=!in->low;
    if (in->low) {
        in->fall=in->candidate;
        in->fall_slope=in->slope;
        in->fall_seen=true;
        in->tip=0;
        in->age=in->gate=0;
        return false;
    }
    if (!in->fall_seen) return false;
    in->fall_seen=false;
    double width=in->candidate-in->fall;
    double error=fmin(fabs(width-56)/6,fmin(fabs(width-113)/8,fabs(width-655)/8));
    if (error>1) return false;
    double lag=in->fall-in->video_edge;
    if (in->have_video_edge && lag>=0 && lag<=DG_PAL_MAX_LAG+1) {
        if (!in->measured_delay) in->branch_delay=lag;
        else in->branch_delay+=.125*(lag-in->branch_delay);
        in->measured_delay=true;
    }
    in->have_video_edge=false;
    if (fabs(width-113)<=8) {
        in->gate=104;
        in->porch=0;
    }
    double slope=fmin(in->fall_slope,in->slope);
    double confidence=fmin(1,slope/.02)*(1-.5*error);
    *event=(pal_pulse){in->fall,in->candidate,confidence,in->black+in->dc,in->gain};
    return true;
}
