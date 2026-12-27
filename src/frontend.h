#ifndef DG_FRONTEND_H
#define DG_FRONTEND_H
#include "degraded/pal.h"

// Matched-line CVBS is specified into 75 ohms. The open circuit source
// produces twice that voltage. Rise time is the 10-90% interval.
typedef struct { double factor,alpha,voltage; } pal_driver;
bool pal_driver_init(pal_driver *tx,double rise_ns,double termination);
double pal_drive(pal_driver *tx,double sample);

typedef struct {
    double fall,rise,quality,black,gain;
} pal_pulse;
typedef bool (*pal_pulse_sink)(void *,const pal_pulse *);

enum { PAL_SEARCH_SAMPLES=6144 };
typedef struct {
    double video[PAL_SEARCH_SAMPLES],sync[PAL_SEARCH_SAMPLES];
    unsigned buffered;
    bool ready,low,pending,fall_seen;
    double dc,black,gain,previous,alpha;
    double candidate,slope,fall,fall_slope;
    double prior_video,video_edge,branch_delay;
    bool have_video_edge,measured_delay;
    unsigned age,gate;
    double tip,porch;
    uint64_t position;
    pal_pulse_sink report;
    void *context;
} pal_input;

void pal_input_init(pal_input *in,pal_pulse_sink report,void *context);
void pal_input_acquire(pal_input *in);
// Only RX voltages and the local sample clock are available here.
// Return true on a complete, qualified pulse.
bool pal_input_sample(pal_input *in,double video,double sync,double *restored,pal_pulse *event);
bool pal625_receive(dg_pal_receiver *r,pal_input *in,const double *video,const double *sync,
                    size_t count,dg_pal_sink sink,void *context);
#endif
