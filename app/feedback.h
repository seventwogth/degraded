#ifndef DEGRADED_FEEDBACK_H
#define DEGRADED_FEEDBACK_H

#include "degraded/display.h"

typedef struct feedback feedback;
typedef struct {
    double input,gain,zoom,angle,black;
} loop_settings;

// Delay in completed 20 ms fields. The camera observes the same integral
// as the viewer, with exposure and decay specified in seconds.
feedback *feedback_create(unsigned delay,double exposure,double decay);
void feedback_destroy(feedback *f);
// The RGB mixer changes the active pixels in place. Timing stays with
// the incoming raster. Call once per field, including empty ones.
bool feedback_field(feedback *f,dg_pal_line *lines,size_t n,loop_settings settings,
                    uint8_t *pixels,double *mean);

#endif
