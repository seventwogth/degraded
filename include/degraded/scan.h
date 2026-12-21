#ifndef DEGRADED_SCAN_H
#define DEGRADED_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Mono audio at 48 kHz, packed RGB24 in row order. Gray transmits luma.
enum { DG_SCAN_RATE=48000 };
typedef enum { DG_SCAN_GRAY, DG_SCAN_M1 } dg_scan_mode;

typedef struct {
    unsigned width,height;
    size_t samples;
} dg_scan_format;

// Zero sizes for unknown modes.
dg_scan_format dg_scan_get_format(dg_scan_mode mode);

// Allocate width*height*3 bytes for rgb and format.samples doubles for audio.
bool dg_scan_encode(dg_scan_mode mode,const uint8_t *rgb,double *audio);

typedef struct {
    bool correct_time,correct_tone;
    unsigned window;  // Odd, 65..145 samples. 81 by default in the CLI.
} dg_scan_receiver;

typedef struct {
    double sync_end;   // Sample position, measured or interpolated.
    double speed;      // Nominal line period / observed line period.
    unsigned missing;  // Lost component samples (one per pixel for gray).
    bool detected;     // False if the sync was interpolated.
} dg_scan_line;

// Requires a pilot (gray) or the Martin M1 calibration header including VIS.
// The trace, if requested, has format.height entries. No encoder clock input.
bool dg_scan_decode(dg_scan_mode mode,const double *audio,size_t count,
                    dg_scan_receiver receiver,uint8_t *rgb,dg_scan_line *trace);

#endif
