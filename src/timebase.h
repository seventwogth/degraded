#ifndef DG_TIMEBASE_H
#define DG_TIMEBASE_H

#include <stdbool.h>
#include <stdint.h>

// Local timestamp = tick + remainder / denominator. Event numbers refer
// to the driving timeline, independently of the local oscillator.
typedef struct { uint64_t tick, remainder; } dg_stamp;
typedef struct {
    uint64_t event, denominator;
    dg_stamp now, step;
} dg_clock;

// Nominal local ticks per event, corrected once for both clock errors.
// Each ppm input is rounded to the nearest millionth of one ppm.
bool dg_clock_init(dg_clock *clock,uint64_t num,uint64_t den,double local_ppm,double event_ppm);
// Fails atomically on overflow of either counter.
bool dg_clock_advance(dg_clock *clock,uint64_t events);
bool dg_clock_equal(const dg_clock *a,const dg_clock *b);
static inline double dg_clock_phase(const dg_clock *clock) {
    return (double)clock->now.remainder/clock->denominator;
}
static inline double dg_clock_rate(const dg_clock *clock) {
    return clock->step.tick+(double)clock->step.remainder/clock->denominator;
}

#endif
