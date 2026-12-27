#ifndef DG_BRIDGE_H
#define DG_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct dg_bridge dg_bridge;
typedef struct { size_t consumed,produced; bool finished; } dg_transfer;

// Input samples per output = step / den in [1/2,2]. Initial source position
// is phase / den in [0,1). Use the worst-case step to set the anti-alias
// filter. Zero slew fixes the ratio and permits an exact unity bypass.
dg_bridge *dg_bridge_create(uint64_t step,uint64_t den,uint64_t phase,
                            uint64_t max_step,uint64_t slew);
void dg_bridge_destroy(dg_bridge *b);
unsigned dg_bridge_latency(const dg_bridge *b); // lookahead in input ticks
// Approach a new ratio by at most slew / den per output, without phase reset.
bool dg_bridge_target(dg_bridge *b,uint64_t step);

// Non-overlapping buffers. Resubmit unconsumed input, even on the last call.
// End is latched once all offered final input is consumed. Drain with empty
// input until finished. Zero outside [0, input length), no extra tail frames.
bool dg_bridge_process(dg_bridge *b,const double *in,size_t count,bool end,
                       double *out,size_t capacity,dg_transfer *result);

#endif
