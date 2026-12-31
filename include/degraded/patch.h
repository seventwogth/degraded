#ifndef DEGRADED_PATCH_H
#define DEGRADED_PATCH_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// One clock per compiled plan. Channel samples are interleaved. Ranges are
// nominal connection contracts, not limiters. An explicit converter is
// required between unlike units or clock domains. See dg_bridge_between
// in degraded/bridge.h for a queue between two plans.
typedef enum { DG_VOLTS, DG_LINEAR_LIGHT, DG_CONTROL, DG_YUV_VOLTS } dg_unit;
typedef struct {
    dg_unit unit;
    uint32_t clock_id,rate_hz,channels;
    double low,high;
} dg_port_spec;

typedef enum { DG_SOURCE, DG_SINK, DG_SUM, DG_RANDOM, DG_RC, DG_MEMORY } dg_op;
typedef struct {
    dg_op kind;
    union {
        struct { double a,b; } gain;
        struct { uint32_t seed; double peak; } noise;
        struct { double ohms,farads; } rc;
        size_t delay;
    };
} dg_operator;

typedef struct { uint64_t owner; size_t index; } dg_port;
typedef struct {
    char name[48];
    dg_port_spec spec;
    dg_op kind;
    unsigned version,inputs;
    size_t latency,history; // local frames, not cumulative
} dg_port_info;

typedef struct dg_patch dg_patch;
typedef struct dg_plan dg_plan;
typedef struct dg_runtime dg_runtime;

// A handle identifies a node's output (or its external sink). Inlets 0
// and 1 are named a and b. Failed construction returns a zero owner.
dg_patch *dg_patch_create(void);
void dg_patch_destroy(dg_patch *patch);
dg_port dg_patch_add(dg_patch *patch,const char *name,dg_port_spec spec,dg_operator op);
bool dg_patch_connect(dg_patch *patch,dg_port from,dg_port to,unsigned inlet);
const char *dg_patch_error(const dg_patch *patch);

// Immutable snapshot, independent of the builder. Destroy runtimes first.
// Every cycle needs a DG_MEMORY delay. All delays read old values before
// any writes on the same tick. On failure inspect dg_patch_error before
// the next builder operation for the path of an instantaneous cycle.
dg_plan *dg_patch_compile(dg_patch *patch);
const dg_port_info *dg_plan_info(const dg_plan *plan,dg_port port);
void dg_plan_destroy(dg_plan *plan);
dg_runtime *dg_runtime_create(const dg_plan *plan);
void dg_runtime_reset(dg_runtime *state);
void dg_runtime_destroy(dg_runtime *state);
uint64_t dg_runtime_position(const dg_runtime *state);

typedef struct { dg_port port; const double *samples; } dg_feed;
typedef struct { dg_port port; double *samples; } dg_tap;
// Bind each external source exactly once. Any output can be observed
// zero or more times. Supply disjoint buffers, valid for this call only.
// No allocation or retained signal pointers. Invalid arguments are atomic.
bool dg_patch_process(dg_runtime *state,size_t frames,const dg_feed *feeds,size_t inputs,
                      const dg_tap *taps,size_t outputs);
#endif
