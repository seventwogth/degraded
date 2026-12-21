#ifndef DEGRADED_SAMPLES_H
#define DEGRADED_SAMPLES_H

#include <stdbool.h>
#include <stdio.h>

// Raw, little-endian IEEE binary32, one sample per value.
double *read_signal(const char *path, size_t *length);
bool write_signal(const char *path, const double *samples, size_t count);
bool write_samples(FILE *file,const double *samples,size_t count);

#endif
