#ifndef DEGRADED_PAL_H
#define DEGRADED_PAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Common sampling grid for the PAL-01 line fixture and PAL-03 (625/50).
enum {
    DG_PAL_RATE = 24000000,
    DG_PAL_H = 1536,
    DG_PAL_WIDTH = 1248,
    DG_PAL_RGB = DG_PAL_WIDTH * 3,
    DG_PAL_ROWS = 576,
    DG_PAL_FIELD = 480000,
    DG_PAL_CYCLE = 2500, // whole lines
    DG_PAL_MAX_LAG = 35
};

typedef struct dg_pal_encoder dg_pal_encoder;
dg_pal_encoder *dg_pal_encoder_create(void);
void dg_pal_encoder_destroy(dg_pal_encoder *encoder);
// Non-overlapping interleaved R'G'B' in [0,1] (NULL for black) and output in volts.
// Index from zero determines transmitter phase. No index is sent to the receiver.
void dg_pal_encode(dg_pal_encoder *encoder, uint64_t index, bool burst,
                   const double rgb[DG_PAL_RGB], double output[DG_PAL_H]);

// Index 0 starts on line 1 of colour field 1. Half-lines share an output
// buffer. Return the source row in the woven frame, or -1 during blanking.
int dg_pal625_row(uint64_t index);
void dg_pal625_encode(dg_pal_encoder *encoder, uint64_t index,
                      const double rgb[DG_PAL_RGB], double output[DG_PAL_H]);

typedef enum { DG_PAL_NO_BURST, DG_PAL_ACQUIRING, DG_PAL_COLOR } dg_pal_state;
typedef struct {
    uint64_t start;
    // Set after vertical and colour acquisition. field=0 means unidentified.
    // origin: first broad pulse. phase_rad: extrapolated U phase there.
    uint64_t origin;
    unsigned field, number; // 1..8, 1..625
    double phase_rad;
    double burst_v, burst_rad;
    int sign;
    dg_pal_state state;
    uint8_t rgb[DG_PAL_RGB];
    // Optional flywheel receiver. Timing corrections drive the CRT beam.
    bool h_sync,v_sync;
    double h_error,v_error; // samples and raster rows
    double expansion,saturation; // relative raster growth, colour recovery gain
    // Closed-loop receiver only. Phase error is valid when h_sync is true.
    bool h_locked;
    double h_phase,h_period; // measured edge minus prediction, NCO period (samples)
    bool v_locked,c_locked,c_sync;
    double v_phase,v_period; // most recent field error and period (samples)
    double c_phase,c_hz; // phase detector (rad, valid with c_sync), oscillator (Hz)
    // Fractional ADC ticks before correction. Edge times require h_sync /
    // v_sync. parity_sync requires the complete V-to-H pattern. Without
    // field_id, field=1/2 only indicates the raster parity in PLL mode.
    double h_predict,h_edge,v_predict,v_edge;
    bool parity_sync,field_id;
    // Carrier phase at burst centre before the loop correction, radians.
    // The first valid pair seeds the prediction. c_reference requires c_sync.
    double c_predict,c_reference;
} dg_pal_line;

typedef struct dg_pal_receiver dg_pal_receiver;
// Number of samples of delay from the sync branch to compensate (0..35).
dg_pal_receiver *dg_pal_receiver_create(unsigned sync_lag);
void dg_pal_receiver_destroy(dg_pal_receiver *receiver);
void dg_pal_receiver_reset(dg_pal_receiver *receiver);
// Enable a free-running raster after initial PAL-03 acquisition. Resets lock.
void dg_pal_receiver_flywheel(dg_pal_receiver *receiver,bool enabled);
// Select all three PLLs instead of fixed-grid decoding. The line oscillator
// free-runs at nominal line frequency * (1 + ppm/1e6), |ppm| <= 2000.
// sync_delay is the sync branch's fractional threshold delay in samples.
// Resets acquisition. Calling dg_pal_receiver_flywheel leaves PLL mode.
bool dg_pal_receiver_pll(dg_pal_receiver *receiver,double ppm,double sync_delay);
// Independent free-running field and colour oscillators (defaults 0 ppm).
// Call after selecting PLL mode. Resets acquisition.
bool dg_pal_receiver_oscillators(dg_pal_receiver *receiver,double field_ppm,double colour_ppm);

// Supply finite, contiguous voltages at DG_PAL_RATE. Both channels start at
// the same sample. Called synchronously with a borrowed line. Return false to stop.
// On callback failure discard or reset the receiver. No heap allocation in decode.
typedef bool (*dg_pal_sink)(void *context, const dg_pal_line *line);
bool dg_pal_decode(dg_pal_receiver *receiver, const double *video, const double *sync,
                   size_t count, dg_pal_sink sink, void *context);

#endif
