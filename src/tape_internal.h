#ifndef DEGRADED_TAPE_INTERNAL_H
#define DEGRADED_TAPE_INTERNAL_H

#include "degraded/tape.h"
#include "degraded/magnetic.h"

struct dg_tape {
    uint32_t rate,noise_seed;
    double noise_peak;
    size_t count, defect_count;
    dg_tape_defect *defects;
    dg_magnetic_cell *cells;
    double *mm;
    double level[];
};

dg_tape *dg_tape_allocate(uint32_t rate,size_t count,size_t defects,bool magnetic);
bool dg_tape_valid_mark(const dg_tape_defect *d,double end);
double dg_tape_noise_at(const dg_tape *t,size_t index);

#endif
