#ifndef DEGRADED_DISPLAY_H
#define DEGRADED_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "degraded/pal.h"

// Fraction of a unit-energy exponential flash at t=0 captured during
// [open,close], in seconds relative to excitation. tau > 0, finite times.
double dg_phosphor(double open,double close,double tau);

enum { DG_CRT_WIDTH=768, DG_CRT_BYTES=DG_CRT_WIDTH*DG_PAL_ROWS*3 };
typedef struct dg_crt dg_crt;
// Initially dark PAL screen. Exposure (0, 40 ms] and decay > 0 in seconds.
dg_crt *dg_crt_create(double exposure,double decay);
void dg_crt_destroy(dg_crt *crt);
// Advance by 20 ms. Supply all active lines starting in this interval
// in chronological order, with absolute sample offsets starting at zero.
// An empty field still advances the phosphor. Outputs 768x576 RGB24.
bool dg_crt_field(dg_crt *crt,const dg_pal_line *lines,size_t count,
                  uint8_t rgb[DG_CRT_BYTES]);
// Same exposure and advance, also returning the integrated linear RGB dose
// after the beam footprint, before display clipping and gamma. Buffers do not overlap.
bool dg_crt_field_light(dg_crt *crt,const dg_pal_line *lines,size_t count,
                        uint8_t rgb[DG_CRT_BYTES],float light[DG_CRT_BYTES]);
// Single exposure at an arbitrary end sample from the complete line history.
bool dg_crt_snapshot(const dg_pal_line *lines,size_t count,uint64_t end,
                     double exposure,double decay,uint8_t rgb[DG_CRT_BYTES]);

typedef enum { DG_QUANTIZE, DG_BAYER, DG_FLOYD_STEINBERG } dg_method;
// Contiguous non-overlapping width*height planes: finite intensity [0,1]
// to 8-bit codes, 2..256 levels. Error diffusion uses two scratch rows.
bool dg_quantize(const double *input,uint8_t *out,size_t width,size_t height,
                 unsigned levels,dg_method method);

// Fit an 8 x 16 tile of finite values in [0,1] to the built-in bitmap atlas.
// Top-left pointer, stride in doubles >= 8. mask is 8 packed rows (MSB
// left), each shown twice vertically. May pass NULL for the output mask.
char dg_ascii(const double *tile,size_t stride,uint8_t mask[8]);

#endif
