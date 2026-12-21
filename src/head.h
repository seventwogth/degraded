#ifndef DEGRADED_INTERNAL_HEAD_H
#define DEGRADED_INTERNAL_HEAD_H

#include "degraded/tape.h"

bool dg_head_valid(const dg_tape_head *head);

// In-place offline response on a uniform grid. One step is length_mm/count.
bool dg_head_filter(const dg_tape_head *head,double length_mm,double *grid,size_t count);

#endif
