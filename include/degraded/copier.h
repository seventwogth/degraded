#ifndef DEGRADED_COPIER_H
#define DEGRADED_COPIER_H

#include <stdbool.h>
#include <stdint.h>

// Centre relative to pixel (0,0). A zero peak disables the Gaussian spot.
typedef struct {
    double x_mm, y_mm, sigma_mm, peak;
} dg_copy_spot;

typedef struct {
    double dots_per_mm;                 // Shared sheet and machine grid, 1..100.
    double optics_mm, fuse_mm;          // Gaussian sigmas, 0..8 samples each.
    double read_noise;                  // Peak exposure error.
    double threshold, transition;       // Charge at half development, full width (0 = hard).
    double transfer, transfer_noise;    // Fraction of toner transferred and peak variation.
    double paper, toner, texture;       // Reflectances and peak variation of bare paper.
    dg_copy_spot glass, drum;           // Obscured light, excess toner.
    double drum_pitch_mm;               // Distance travelled per revolution.
} dg_copier;

typedef struct {
    double dx_mm, dy_mm, scale;         // Scale about sheet centre, then shift right/down.
} dg_copy_pose;

// Packed row-major width*height doubles, linear reflectance or exposure in [0,1].
// Input and output must be disjoint. Each call uses one temporary plane.
// The same sheet can be read repeatedly without resampling its paper texture.
// Noise is uniform, with separate seeds for each reading and new sheet.
bool dg_copier_read(const dg_copier *c, unsigned width, unsigned height,
                    const double *sheet, dg_copy_pose pose, uint32_t read_seed, double *exposure);
bool dg_copier_print(const dg_copier *c, unsigned width, unsigned height,
                     const double *exposure, uint32_t sheet_seed, double *sheet);

#endif
