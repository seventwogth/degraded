#ifndef DEGRADED_VHS_H
#define DEGRADED_VHS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { DG_VHS_SP=1, DG_VHS_WORN, DG_VHS_TRACKING } dg_vhs_profile;
// A circular defect on the unwrapped PAL SP tape. Coordinates start at
// the beginning of the first scan. Radius zero disables the defect.
typedef struct {
    double x_mm,y_mm,radius_mm;
} dg_vhs_scar;

typedef struct {
    dg_vhs_profile profile;
    uint32_t tape_seed, player_seed;
    bool compensate;
    bool custom_dropouts;
    double dropouts; // expected defect starts per field (0..10) when custom
    double instability; // 0 = reference transport, up to 2
    double event_rate; // mean incident attempts per second at 50 fields/s
    dg_vhs_scar scar;
    double tracking_um; // Static offset normal to the track, -49..49 um.
} dg_vhs_options;

typedef struct {
    uint64_t start;
    double offset, contact; // residual time error in samples and relative RF level
    unsigned first, length, replaced; // defect in active window, length 0 if none
    bool switching;
    double crease,slip,fade; // local strength of the three disturbances
    double sync_gain,burst_gain,burst_error; // porch amplitudes and phase error (rad)
    uint32_t track;
    double x_mm,y_mm; // Head centre at the start of the active window.
    double cross_um,overlap;
    unsigned scar_first,scar_length; // Explicit defect, separate from random damage.
} dg_vhs_trace;

typedef bool (*dg_vhs_probe)(void *context,const dg_vhs_trace *trace);

// Offline approximation for a complete PAL-03 stream at 24 MHz. Non-overlapping
// buffers of count doubles in volts. Output is rounded to float32 for replay.
// Optional synchronous probe receives a borrowed trace for each identified
// picture line. On failure discard the output. No state persists between calls.
bool dg_vhs_play(const double *input,double *output,size_t count,
                 const dg_vhs_options *options,dg_vhs_probe probe,void *context);
#endif
