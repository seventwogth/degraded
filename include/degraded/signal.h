#ifndef DEGRADED_SIGNAL_H
#define DEGRADED_SIGNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Single-rate graph of scalar voltages. Node IDs belong to one graph.
// Configure before rendering. Reset restores initial state and unlocks wiring.
typedef struct dg_graph dg_graph;
typedef size_t dg_node;
#define DG_INPUT ((dg_node)0)
#define DG_INVALID SIZE_MAX

typedef struct {
    dg_node node;
    double *samples;
} dg_probe;

dg_graph *dg_graph_create(uint32_t rate_hz);
void dg_graph_destroy(dg_graph *graph);
void dg_graph_reset(dg_graph *graph);
uint32_t dg_graph_rate(const dg_graph *graph);
uint64_t dg_graph_position(const dg_graph *graph);

// Constructors return DG_INVALID on bad parameters, locked graph or allocation failure.
// Sine starts at zero. Noise is uniform in [-peak_v, peak_v) with a private seed.
dg_node dg_sine(dg_graph *graph, double frequency_hz, double peak_v);
dg_node dg_noise(dg_graph *graph, uint32_t seed, double peak_v);
dg_node dg_mix(dg_graph *graph, dg_node a, double gain_a, dg_node b, double gain_b);
// Capacitor voltage at the end of the interval, with a constant input over it.
dg_node dg_lowpass_rc(dg_graph *graph, dg_node input, double ohms, double farads);
dg_node dg_delay(dg_graph *graph, dg_node input, size_t samples);
// Only delays (at least one sample) may refer to a later node, enabling feedback.
bool dg_delay_connect(dg_graph *graph, dg_node delay, dg_node input);

// Process count samples, advancing the clock even with no probes. NULL input = silence.
// Caller owns contiguous, disjoint buffers of count doubles. No buffer is retained.
// Pass finite input. Invalid arguments fail before the first sample. No allocation.
bool dg_render(dg_graph *graph, const double *input, size_t count,
               const dg_probe *probes, size_t probe_count);

#endif
