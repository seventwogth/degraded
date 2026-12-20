#ifndef DEGRADED_SOURCE_H
#define DEGRADED_SOURCE_H

#include "degraded/pal.h"

enum { DEMO_LINES=256 };
double *generate(const char *image_path, unsigned drop_first, unsigned drop_count);
double *read_signal(const char *path, size_t *length);
bool write_signal(const char *path, const double *samples, size_t count);
bool write_png(const char *path, const dg_pal_line *lines, size_t height);

#endif
