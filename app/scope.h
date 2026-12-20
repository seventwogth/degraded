#ifndef DEGRADED_SCOPE_H
#define DEGRADED_SCOPE_H

#include "degraded/pal.h"

// First 64 us of the input stream, including any partial line at startup.
typedef struct {
    double channel[DG_PAL_H],video[DG_PAL_H],sync[DG_PAL_H];
} scope;

bool write_scope_csv(const char *path,const double *source,size_t count,const scope *s);
bool write_scope_svg(const char *path,const double *source,size_t count,const scope *s);

#endif
