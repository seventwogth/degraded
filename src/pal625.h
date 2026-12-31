#ifndef DEGRADED_PAL625_INTERNAL_H
#define DEGRADED_PAL625_INTERNAL_H

#include "degraded/pal.h"
#include "timebase.h"

void pal625_carrier(dg_pal_encoder *encoder,const dg_clock *cycles_per_line);

typedef struct {
    uint64_t origin, last;
    unsigned count, pre, field;
    bool aligned, second;
    double phase;
} field_clock;

void pal625_pulse(field_clock *c, uint64_t start, uint64_t width);
void pal625_label(field_clock *c, dg_pal_line *line, double carrier_rad);
void pal625_identify(field_clock *c,dg_pal_line *line,unsigned number,double advance);
void pal625_window(unsigned number, int *left, int *right);

typedef struct {
    double base,period,origin,observed,error,deadline;
    unsigned good;
    bool initialized,locked,present;
} vertical_pll;

typedef struct {
    double base,rate,phase,time;
    unsigned good,missed;
    bool initialized,locked;
} colour_pll;

typedef struct {
    double start,period,free_period,integral;
    double edge,prior,group,last,first_h;
    unsigned good,missed,pulses,number;
    bool running,locked,new_group,parity_sync;
    field_clock field;
    vertical_pll frame;
    colour_pll colour;
} pal_pll;

void pal_pll_pulse(pal_pll *p,double start,double width);
void pal_pll_line(pal_pll *p,dg_pal_line *line,double omega);
double pal_pll_colour(pal_pll *p,dg_pal_line *line,double omega,double centre,double *step);


// Centred in-place FIR with 2*radius+1 taps and DG_PAL_WIDTH+2*radius scratch.
void pal625_filter(double *row,const double *h,double *scratch,int radius,bool carrier);

#endif
