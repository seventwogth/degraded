#ifndef DEGRADED_RASTER_H
#define DEGRADED_RASTER_H

#include "degraded/pal.h"
#include <stdio.h>

// Private, native-endian handoff between two processes from the same build.
// Each field starts with a line count. Retain beam timing and deflection
// separately from RGB. Never serialize struct padding or receiver internals.
enum { RASTER_LIMIT = 320 };
bool raster_write(const char *path,const dg_pal_line *lines,size_t count,size_t fields);
bool raster_read(FILE *f,dg_pal_line *lines,size_t *count,uint64_t field);

#endif
