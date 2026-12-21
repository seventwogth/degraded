#ifndef DEGRADED_PAL625_INTERNAL_H
#define DEGRADED_PAL625_INTERNAL_H

#include "degraded/pal.h"

typedef struct {
    uint64_t origin, last;
    unsigned count, pre, field;
    bool aligned, second;
    double phase;
} field_clock;

void pal625_pulse(field_clock *c, uint64_t start, uint64_t width);
void pal625_label(field_clock *c, dg_pal_line *line, double carrier_rad);
void pal625_window(unsigned number, int *left, int *right);


// Centred in-place FIR with 2*radius+1 taps and DG_PAL_WIDTH+2*radius scratch.
void pal625_filter(double *row,const double *h,double *scratch,int radius,bool carrier);

#endif
