#ifndef DEGRADED_SAMPLING_H
#define DEGRADED_SAMPLING_H

#include "degraded/pal.h"
#include <math.h>

enum { DEMO_LINES=256 };

// PAL-02 takes a single bilinear sample at the centre of each cell.
// Indexes outside the central 4:3 crop are used by the lens for stray light.
typedef struct { size_t a,b; double f; } sample_point;

static inline sample_point sample_at(unsigned size,double crop,int index,int count) {
    double p=(size-crop)/2+(index+.5)*crop/count-.5;
    p=fmin(size-1,fmax(0,p));
    size_t a=(size_t)p;
    return (sample_point){a,a+1<size ? a+1 : a,p-a};
}

static inline double interpolate(sample_point x,sample_point y,double a,double b,double c,double d) {
    double top=(1-x.f)*a+x.f*b, bottom=(1-x.f)*c+x.f*d;
    return (1-y.f)*top+y.f*bottom;
}

// Keep the PAL-03 raster and field timing. Hold the nearest source row
// across successive raster positions without blending neighbouring rows.
static inline int row_center(int row,int from,int to) {
    return (2*row+1)*to/(2*from);
}

static inline int source_row(int row) {
    return row_center(row,DG_PAL_ROWS,DEMO_LINES);
}

void image_row(const uint8_t *data,unsigned width,unsigned height,int row,double *rgb);

#endif
