#ifndef DEGRADED_LENS_H
#define DEGRADED_LENS_H

#include "degraded/pal.h"

enum { CCD_COLS=500, CCD_ROWS=DG_PAL_ROWS };
typedef double sensor_plane[CCD_ROWS][CCD_COLS][3];

typedef struct {
    bool camcorder,lens,linear,projected;
    double smear,focus_m,f_number,shutter_ms,fps,gain;
    unsigned source_height;
    double sensor_noise,drift,lag;
    uint32_t camera_seed,device_seed;
} camera_settings;

typedef struct lens lens;
lens *lens_create(unsigned width,unsigned height,const camera_settings *settings);
void lens_destroy(lens *optics);
// Project a planar emitter or integrate rays already projected by a 3D
// renderer (geometry and defocus supplied by the renderer). The output is
// relative irradiance, before the shutter, saturation and readout.
bool lens_project(lens *optics,const uint8_t *pixels,sensor_plane light);

#endif
