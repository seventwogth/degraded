#ifndef DG_PAL_CHANNEL_H
#define DG_PAL_CHANNEL_H

#include "degraded/patch.h"

typedef struct {
    dg_plan *plan;
    dg_port input,channel,video,sync;
} pal_channel;

// SI units. rs=0 models a buffered sync branch.
pal_channel pal_channel_compile(uint32_t seed,double echo,double noise,double channel_c,
                                double r,double rs,double c);
#endif
