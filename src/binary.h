#ifndef DEGRADED_BINARY_H
#define DEGRADED_BINARY_H

#include <float.h>
#include <stdint.h>
#include <string.h>

_Static_assert(sizeof(double)==8 && FLT_RADIX==2 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,
               "Tape images need IEEE binary64");

// Fixed-width little-endian fields shared by tape image formats.
static inline void put(uint8_t *p,uint64_t x,int n) {
    for (int i=0;i<n;++i) { p[i]=(uint8_t)x; x>>=8; }
}

static inline uint64_t get(const uint8_t *p,int n) {
    uint64_t x=0;
    while (n) x=(x<<8)|p[--n];
    return x;
}

static inline void encode(uint8_t *p,double value) {
    uint64_t bits;
    memcpy(&bits,&value,8);
    put(p,bits,8);
}

static inline double decode(const uint8_t *p) {
    uint64_t bits=get(p,8);
    double x;
    memcpy(&x,&bits,8);
    return x;
}

#endif
