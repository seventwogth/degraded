#ifndef DEGRADED_PAL_H
#define DEGRADED_PAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Ordinary active lines of the PAL-01 fixture. No field or vertical blanking.
enum {
    DG_PAL_RATE = 24000000,
    DG_PAL_H = 1536,
    DG_PAL_WIDTH = 1248,
    DG_PAL_RGB = DG_PAL_WIDTH * 3,
    DG_PAL_MAX_LAG = 35
};

typedef struct dg_pal_encoder dg_pal_encoder;
dg_pal_encoder *dg_pal_encoder_create(void);
void dg_pal_encoder_destroy(dg_pal_encoder *encoder);
// Non-overlapping interleaved R'G'B' in [0,1] and output in volts.
// Index from zero determines transmitter phase. No index is sent to the receiver.
void dg_pal_encode(dg_pal_encoder *encoder, uint64_t index, bool burst,
                   const double rgb[DG_PAL_RGB], double output[DG_PAL_H]);

typedef enum { DG_PAL_NO_BURST, DG_PAL_ACQUIRING, DG_PAL_COLOR } dg_pal_state;
typedef struct {
    uint64_t start;
    double burst_v, burst_rad;
    int sign;
    dg_pal_state state;
    uint8_t rgb[DG_PAL_RGB];
} dg_pal_line;

typedef struct dg_pal_receiver dg_pal_receiver;
// Number of samples of delay from the sync branch to compensate (0..35).
dg_pal_receiver *dg_pal_receiver_create(unsigned sync_lag);
void dg_pal_receiver_destroy(dg_pal_receiver *receiver);
void dg_pal_receiver_reset(dg_pal_receiver *receiver);

// Supply finite, contiguous voltages at DG_PAL_RATE. Both channels start at
// the same sample. Called synchronously with a borrowed line. Return false to stop.
// On callback failure discard or reset the receiver. No heap allocation in decode.
typedef bool (*dg_pal_sink)(void *context, const dg_pal_line *line);
bool dg_pal_decode(dg_pal_receiver *receiver, const double *video, const double *sync,
                   size_t count, dg_pal_sink sink, void *context);

#endif
