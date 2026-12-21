#ifndef DEGRADED_AUDIO_H
#define DEGRADED_AUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A zero-initialised configuration passes the flux samples through unchanged.
// EMF is -3180 us times the backward derivative. EQ includes the induction
// step, an inverting amplifier and a 3180 us pole. Levels are relative.
typedef enum { DG_FLUX, DG_EMF, DG_EQ_70, DG_EQ_120 } dg_readout;
typedef enum { DG_NR_OFF, DG_NR_ENCODE, DG_NR_DECODE, DG_NR_FILTER } dg_nr_mode;
typedef struct {
    dg_readout readout;
    uint32_t noise_seed;
    double noise_peak; // Uniform line noise after readout, before NR.
    dg_nr_mode nr;
} dg_audio_settings;

typedef struct dg_audio dg_audio;

// Use a separate instance for each pass. Encoding acts on line input alone.
// The detector is an experimental broadband RMS model. Settings are copied.
dg_audio *dg_audio_create(uint32_t rate_hz,const dg_audio_settings *settings);
void dg_audio_destroy(dg_audio *stage);
void dg_audio_reset(dg_audio *stage);
// Process finite, contiguous mono samples in place without allocating.
// On numerical failure discard the output and reset the stage.
bool dg_audio_process(dg_audio *stage,double *samples,size_t count);

#endif
