#ifndef DG_SAMPLING_CLOCK_H
#define DG_SAMPLING_CLOCK_H

#include <stddef.h>
#include <stdint.h>

// Cubic interpolation with the integer address kept separate from the phase.
double dg_voltage_fraction(const double *x,size_t length,uint64_t tick,double fraction);

#endif
