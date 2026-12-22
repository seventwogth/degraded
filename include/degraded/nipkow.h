#ifndef DEGRADED_NIPKOW_H
#define DEGRADED_NIPKOW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 22.4 x 44.8 mm window on the right of the disc. One cell is 0.1 mm square.
enum { DG_NIPKOW_WIDTH=224, DG_NIPKOW_HEIGHT=448, DG_NIPKOW_HOLES=30,
       DG_NIPKOW_RATE=96000, DG_NIPKOW_PIXELS=DG_NIPKOW_WIDTH*DG_NIPKOW_HEIGHT };

typedef struct {
    double rpm;          // 600..900, counterclockwise.
    double phase;        // Initial offset in hole pitches (-30..30).
    double diameter_mm;  // 0.2..0.7, circular holes.
    double cutoff_hz;    // 0 bypasses the one-pole detector or lamp, otherwise 1..48000.
} dg_nipkow_config;

typedef struct {
    unsigned hole;       // Zero-based, outermost first.
    double x_mm, y_mm;   // From top left of window, may be outside.
} dg_nipkow_spot;

typedef struct dg_nipkow dg_nipkow;

// A transmitter borrows source until destroy: fixed, row-major linear light [0,1],
// DG_NIPKOW_PIXELS doubles. Pass NULL for an independent receiver.
dg_nipkow *dg_nipkow_create(dg_nipkow_config config,const double *source);
void dg_nipkow_destroy(dg_nipkow *disc);

// Unwrapped position at the next sample boundary, in pitches. A pitch is 12 degrees.
double dg_nipkow_phase(const dg_nipkow *disc);
// Centre of the aperture at the midpoint of the next sample interval.
dg_nipkow_spot dg_nipkow_next(const dg_nipkow *disc);

// Advance count samples. All buffers are disjoint. No frame resets or allocations.
// The receiver ADDS relative lamp brightness integrated in seconds to a caller-owned
// DG_NIPKOW_PIXELS plane. Clear it only at the start of a new exposure.
bool dg_nipkow_transmit(dg_nipkow *disc,double *volts,size_t count);
bool dg_nipkow_receive(dg_nipkow *disc,const double *volts,size_t count,double *exposure);

#endif
