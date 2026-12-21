#ifndef DEGRADED_MAGNETIC_H
#define DEGRADED_MAGNETIC_H

// One material position. Initialise to {0} for a demagnetised cell.
// Each element stores a switching boundary, not an audio sample.
// Copy the whole cell to preserve its history between passes.
enum { DG_MAGNETIC_GROUPS=24 };
typedef struct {
    double boundary[DG_MAGNETIC_GROUPS];
} dg_magnetic_cell;

// M/Ms after the last field, or NaN for a null pointer.
double dg_magnetic_level(const dg_magnetic_cell *cell);

// Follow a monotone segment to a new field H (relative units). Returns
// M/Ms, or NaN without changing the cell on invalid input.
double dg_magnetic_step(dg_magnetic_cell *cell,double field);

// Quasistatic departure from the record gap. Hold the audio field fixed
// over the AC extrema and reduce the envelope linearly to zero. The AC
// peak is nonnegative, cycles >= 1. A zero audio field models AC erasure.
// Returns remanent M/Ms. Invalid input returns NaN and leaves state intact.
double dg_magnetic_expose(dg_magnetic_cell *cell,double audio_field,
                          double ac_peak,unsigned cycles);

#endif
