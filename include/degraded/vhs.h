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
    bool chroma_2h; // Average recovered chroma with the input two lines earlier.
    bool truth; // Diagnostic map-based concealment, mutually exclusive with compensate.
    bool detect_rf; // Share noisy pre-limiter RF with detector and colour AGC.
} dg_vhs_options;

// Causal envelope detector, 24 MHz, nominal input magnitude 1. Zero-init
// at startup. Supply only observed, nonnegative RF magnitudes. An extended
// loss can indicate tracking trouble, but RF alone cannot identify its cause.
typedef enum { DG_RF_OK, DG_RF_DROP, DG_RF_LOSS } dg_rf_state;
typedef struct {
    dg_rf_state state;
    unsigned low,high;
} dg_rf_detector;
dg_rf_state dg_rf_step(dg_rf_detector *detector,double magnitude);

// At most two source defects per line. End is exclusive; empty = {0,0}.
typedef struct { unsigned first,end; } dg_vhs_range;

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
    // Measured before the limiter and additive electronics noise. RF levels
    // are RMS magnitudes of complex amplitudes over the active part of a line.
    double main_rf,side_rf,mixed_rf,side_chroma;
    double side_overlap; // Sum over other recorded tracks in the aperture.
    int side_delta; // Strongest geometric overlap relative to track, 0 if absent.
    // Only for chroma_2h. RMS of the full active U,V vector before/after
    // the comb, including samples that bypass the filter.
    double chroma_in,chroma_out;
    unsigned comb_samples;
    double slope,colour_delay; // samples across line, samples relative to Y
    dg_vhs_range replaced_y[2],replaced_c[2]; // truth mode, output coordinates
    // detect_rf only. First assertion in active-window coordinates,
    // valid when rf_events > 0. Counts exclude blanking.
    double rf_min,rf_rms;
    unsigned rf_first,rf_events,rf_drop_samples,rf_loss_samples;
} dg_vhs_trace;

typedef bool (*dg_vhs_probe)(void *context,const dg_vhs_trace *trace);

// PAL SP medium. One slant track per 20 ms field. Record copies
// the material settings and stores the two magnetic bands at 24 MHz.
// Profile selects the recording bandwidth and default damage at write time.
typedef struct dg_vhs_tape dg_vhs_tape;
dg_vhs_tape *dg_vhs_record(const double *input,size_t count,const dg_vhs_options *options);
void dg_vhs_destroy(dg_vhs_tape *tape);
size_t dg_vhs_count(const dg_vhs_tape *tape);
// Disjoint sample counts for a fixed-grid recording. Only picture windows
// use magnetic readout. bypass = missing picture on a recognized field,
// unknown = no field grid. The compatibility player copies both from input.
typedef struct {
    size_t picture,blanking,bypass,unknown;
} dg_vhs_coverage;
dg_vhs_coverage dg_vhs_inspect(const dg_vhs_tape *tape);
// Save to a new path. Load returns NULL on unsupported or malformed images.
bool dg_vhs_save(const dg_vhs_tape *tape,const char *path);
dg_vhs_tape *dg_vhs_load(const char *path);
// Edit [start,start+count) on the 24 MHz recording grid between passes.
// Peak is a nonnegative relative field (0 preserves, 3 replaces all).
// A weak pass switches only part of the material. Error leaves tape intact.
bool dg_vhs_erase(dg_vhs_tape *tape,size_t start,size_t count,double peak);
// Transfer the source's magnetic bands, retaining destination timing and
// damage. Offsets must differ by whole PAL frames. Overlap is allowed.
bool dg_vhs_overwrite(dg_vhs_tape *tape,size_t start,const dg_vhs_tape *source,
                      size_t from,size_t count,double peak);
// Output has exactly dg_vhs_count(tape) samples. Each call starts a new
// pass. Player profile, tracking, seed, transport and compensation can vary.
// Tape seed, dropouts and scar always come from the medium.
bool dg_vhs_replay(const dg_vhs_tape *tape,double *output,size_t count,
                   const dg_vhs_options *player,dg_vhs_probe probe,void *context);

// Offline approximation for a complete PAL-03 stream at 24 MHz. Non-overlapping
// buffers of count doubles in volts. Output is rounded to float32 for replay.
// Optional synchronous probe receives a borrowed trace for each identified
// picture line. On failure discard the output. No state persists between calls.
bool dg_vhs_play(const double *input,double *output,size_t count,
                 const dg_vhs_options *options,dg_vhs_probe probe,void *context);
#endif
