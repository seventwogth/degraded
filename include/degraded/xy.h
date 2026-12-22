#ifndef DEGRADED_XY_H
#define DEGRADED_XY_H

#include <stdbool.h>
#include <stddef.h>

enum { DG_XY_SIZE=512, DG_XY_PIXELS=DG_XY_SIZE*DG_XY_SIZE };

typedef struct {
    unsigned rate;        // Stereo pairs per second, 8000..192000.
    double decay_s;       // Single exponential phosphor, 1 us..10 s.
    double sigma_px;      // Gaussian beam radius (standard deviation), 0.6..4.
    double bandwidth_hz;  // Matched one-pole deflection channels, 1..rate/2 or 0 to bypass.
} dg_xy_config;

typedef struct dg_xy dg_xy;

dg_xy *dg_xy_create(dg_xy_config config);
void dg_xy_destroy(dg_xy *scope);

// Start a non-overlapping exposure of exactly count sample intervals. The two
// disjoint row-major DG_XY_PIXELS planes are cleared and borrowed until the
// final interval. Units are seconds at full beam current. Excitation measures
// incident dose and light includes the tail of earlier exposures.
bool dg_xy_begin(dg_xy *scope,size_t count,double *excitation,double *light);

// Interleaved XY volts in [-2,2], +/-1 V at the edges, positive Y up. Z is
// relative current [0,1] per interval (NULL = full beam). The first pair sets
// the initial position. Each next pair ends a continuous linear segment.
// NULL xy with NULL z advances time with the beam blanked and position held.
// Buffers are disjoint. No allocation or state changes on rejected input.
bool dg_xy_draw(dg_xy *scope,const double *xy,const double *z,size_t count);
size_t dg_xy_remaining(const dg_xy *scope);

#endif
