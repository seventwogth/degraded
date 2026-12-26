#ifndef DEGRADED_VHS_INTERNAL_H
#define DEGRADED_VHS_INTERNAL_H

#include "degraded/vhs.h"
#include "pal625.h"

enum { W=DG_PAL_WIDTH, H=DG_PAL_H, ACTIVE=252, RADIUS=48, VHS_SCALE=16384 };
static const double turn=6.283185307179586;
static const double radians_mhz=6.283185307179586/24;
static const double vhs_pitch_um=49, vhs_advance_mm=23.39/50, vhs_step_mm=4850./DG_PAL_RATE;

typedef struct { double y[W],u[W],v[W]; } components;
typedef struct { int16_t i,q,u,v; } vhs_point;

// In increasing order of switching field. Each layer ends at a cumulative
// fraction of UINT16_MAX. A NULL waveform is a demagnetised population.
typedef struct {
    uint16_t limit;
    vhs_point *points;
} vhs_layer;

// Only mixed regions need extra storage. Spans are disjoint and ordered.
typedef struct vhs_span {
    struct vhs_span *next;
    size_t start,count,layers;
    vhs_layer layer[];
} vhs_span;
typedef struct {
    uint64_t start,origin;
    double burst_v,burst_rad;
    unsigned field,number;
    int sign;
} vhs_line;

// Stored in .dgv. Keep the original two damage algorithms for saved media.
enum { MAP_CLEAN, MAP_WORN, MAP_CUSTOM, MAP_CLUSTERED };
struct dg_vhs_tape {
    uint32_t seed,map;
    double dropouts;
    dg_vhs_scar scar;
    size_t count,lines,blank_count;
    vhs_line *line;
    vhs_point *point;
    vhs_span *spans;
    float *blank;
};

// The low carrier completes exactly 321 cycles per 8H. A second head
// additionally rotates -90 degrees per scan line, independent of PAL V.
static inline double vhs_phase(uint64_t n,const vhs_line *line) {
    unsigned row=(unsigned)((line->start-line->origin)/H);
    return turn*((n%(8*H))*321./(8*H) - (line->field%2 ? 0 : (row%4)*.25));
}

void vhs_lowpass(double *h,double mhz);
bool vhs_valid_medium(const dg_vhs_tape *t);
bool vhs_layout(const dg_vhs_tape *t,size_t *blank);
vhs_span *vhs_span_create(size_t start,size_t count,size_t layers);
void vhs_spans_destroy(vhs_span *span);
void vhs_project(dg_vhs_tape *t,const vhs_span *span);

#endif
