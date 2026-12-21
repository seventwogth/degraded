#ifndef DEGRADED_TAPE_H
#define DEGRADED_TAPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Forward transport. Each component adds peak * sin(2*pi*hz*t + phase_rad)
// to the speed multiplier. A peak of .001 means 0.1% of mean speed.
// Peaks are nonnegative and sum to less than one. Active components
// require 0 < hz < rate_hz/2. Set unused components to zero.
typedef struct {
    double peak, hz, phase_rad;
} dg_speed_variation;

typedef struct {
    double mm_per_s;
    dg_speed_variation wow, flutter;
} dg_transport;

// A raised-cosine loss fixed to a region of the material. Depth 1 gives
// zero amplitude at the centre. Depth is in [0,1], width is full width.
// Overlapping gains multiply.
typedef struct {
    double center_mm, width_mm, depth;
} dg_tape_defect;

// Linear playback head. Lengths in micrometres. Azimuth is the difference
// between record and playback angles, in degrees (-90,90). Track width
// must be positive for nonzero azimuth. All zeros give ideal point reading.
typedef struct {
    double gap_um, spacing_um, width_um, azimuth_deg;
} dg_tape_head;

// Signed amplitude relative to an ideal head. Nonnegative spatial frequency
// in cycles/mm, zero for the long-wavelength limit. Returns NaN on bad input.
double dg_tape_head_response(const dg_tape_head *head,double cycles_per_mm);

typedef struct dg_tape dg_tape;
typedef struct dg_tape_player dg_tape_player;

// One mono track. No caller data retained. Returns NULL on failure.
// Input must be finite and band-limited for the intended playback speeds.
// This is an ideal recording of amplitude against distance, before modelling
// the magnetic layer, head and equalisation.
dg_tape *dg_tape_record(uint32_t rate_hz, const double *input, size_t count,
                        const dg_transport *drive, const dg_tape_defect *defects,
                        size_t defect_count);
void dg_tape_destroy(dg_tape *tape);
double dg_tape_length_mm(const dg_tape *tape);
uint32_t dg_tape_rate(const dg_tape *tape);
size_t dg_tape_count(const dg_tape *tape);

// Editable magnetic medium. The first drive defines the position grid.
// Writes start at the first grid point >= start_mm, one sample per point.
// Erasure affects [start_mm,end_mm). Invalid or empty edits change nothing.
// Finish edits before creating players. Destroy all players before editing.
dg_tape *dg_tape_blank(uint32_t rate_hz, size_t count, const dg_transport *drive,
                       const dg_tape_defect *defects, size_t defect_count);
bool dg_tape_write(dg_tape *tape,double start_mm,const double *input,size_t count,
                   double gain,double bias,unsigned cycles);
bool dg_tape_erase(dg_tape *tape,double start_mm,double end_mm,double peak,unsigned cycles);

// Fixed noise in material coordinates, before defects and head integration.
// Set once, on a fresh recording. A seed of zero is valid.
bool dg_tape_add_noise(dg_tape *tape,uint32_t seed,double peak);

// DGTAPE v1 stores the complete magnetic state, grid, noise and defects.
// Only magnetic media can be saved. Output path must be new.
bool dg_tape_save(const dg_tape *tape,const char *path);
dg_tape *dg_tape_load(const char *path);

// Players share immutable media. Keep the tape alive until all players
// have been destroyed. Writer and players run at the same sample rate.
dg_tape_player *dg_tape_player_create(const dg_tape *tape, const dg_transport *drive);
// Precompute a spatially filtered copy for this player only. The head
// is fixed for the pass and need not outlive this call. Defects are
// applied before the head. No inductive differentiation or equalisation.
dg_tape_player *dg_tape_player_create_with_head(const dg_tape *tape,const dg_transport *drive,
                                                const dg_tape_head *head);
void dg_tape_player_destroy(dg_tape_player *player);
// Start a fresh pass at the given coordinate, resetting motor phases.
// Position 0 rewinds. An invalid seek leaves the current pass intact.
bool dg_tape_seek(dg_tape_player *player, double mm);

typedef struct {
    double position_mm;
    double source_sample;  // Fractional zero-based input index.
    double gain;           // Local defect gain before head integration.
} dg_tape_trace;

// Write up to count samples and optional parallel trace entries. Both arrays
// need room for count entries and must not overlap. No allocation.
// Returns the number written, zero at end of tape or for invalid arguments.
size_t dg_tape_read(dg_tape_player *player, double *output, dg_tape_trace *trace, size_t count);

#endif
