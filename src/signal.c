#include "degraded/signal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef enum { INPUT, SINE, NOISE, MIX, RC, DELAY } kind;

typedef struct {
    kind type;
    double value;
    union {
        struct { double step, phase, peak; } sine;
        struct { uint32_t seed, state; double peak; } noise;
        struct { dg_node a, b; double ga, gb; } mix;
        struct { dg_node input; double alpha; } rc;
        struct { dg_node input; size_t size, head; double *buffer; } delay;
    };
} node;

struct dg_graph {
    uint32_t rate;
    uint64_t position;
    node *nodes;
    size_t count, capacity;
};

static const double tau = 6.2831853071795864769;

static dg_node append(dg_graph *g, node n) {
    if (!g || g->position) return DG_INVALID;
    if (g->capacity == g->count) {
        if (g->capacity > SIZE_MAX / sizeof(node) / 2) return DG_INVALID;
        size_t cap = g->capacity ? 2 * g->capacity : 8;
        node *nodes = realloc(g->nodes, cap * sizeof(node));
        if (!nodes) return DG_INVALID;
        g->nodes = nodes;
        g->capacity = cap;
    }
    g->nodes[g->count] = n;
    return g->count++;
}

dg_graph *dg_graph_create(uint32_t rate_hz) {
    if (!rate_hz) return NULL;
    dg_graph *g = calloc(1, sizeof(*g));
    if (!g) return NULL;
    g->rate = rate_hz;
    if (append(g, (node){.type=INPUT}) == DG_INVALID) {
        free(g);
        return NULL;
    }
    return g;
}

void dg_graph_destroy(dg_graph *g) {
    if (!g) return;
    for (size_t i=0; i<g->count; ++i)
        if (g->nodes[i].type==DELAY) free(g->nodes[i].delay.buffer);
    free(g->nodes);
    free(g);
}

void dg_graph_reset(dg_graph *g) {
    g->position = 0;
    for (size_t i=0; i<g->count; ++i) {
        node *n = &g->nodes[i];
        n->value = 0;
        switch(n->type) {
            case SINE: n->sine.phase=0; break;
            case NOISE: n->noise.state=n->noise.seed; break;
            case DELAY:
                memset(n->delay.buffer, 0, n->delay.size*sizeof(double));
                n->delay.head=0;
                break;
            default: break;
        }
    }
}

uint32_t dg_graph_rate(const dg_graph *g) { return g->rate; }
uint64_t dg_graph_position(const dg_graph *g) { return g->position; }

dg_node dg_sine(dg_graph *g, double hz, double peak) {
    if (!g || !(hz > 0 && hz < 0.5*g->rate) || !isfinite(peak) || peak < 0)
        return DG_INVALID;
    return append(g, (node){.type=SINE, .sine={.step=hz/g->rate, .peak=peak}});
}

dg_node dg_noise(dg_graph *g, uint32_t seed, double peak) {
    if (!isfinite(peak) || peak < 0) return DG_INVALID;
    return append(g, (node){.type=NOISE, .noise={seed,seed,peak}});
}

dg_node dg_mix(dg_graph *g, dg_node a, double ga, dg_node b, double gb) {
    if (!g || a>=g->count || b>=g->count || !isfinite(ga) || !isfinite(gb))
        return DG_INVALID;
    return append(g, (node){.type=MIX, .mix={a,b,ga,gb}});
}

dg_node dg_lowpass_rc(dg_graph *g, dg_node input, double ohms, double farads) {
    if (!g || input>=g->count || !(ohms>0 && farads>0)) return DG_INVALID;
    double time_samples = ohms * farads * g->rate;
    if (!isfinite(time_samples) || time_samples<=0) return DG_INVALID;
    return append(g, (node){.type=RC, .rc={input,-expm1(-1/time_samples)}});
}

dg_node dg_delay(dg_graph *g, dg_node input, size_t samples) {
    if (!g || g->position || input>=g->count || !samples || samples>SIZE_MAX/sizeof(double))
        return DG_INVALID;
    double *buffer = calloc(samples,sizeof(double));
    if (!buffer) return DG_INVALID;
    dg_node id=append(g, (node){.type=DELAY, .delay={input,samples,0,buffer}});
    if (id==DG_INVALID) free(buffer);
    return id;
}

bool dg_delay_connect(dg_graph *g, dg_node delay, dg_node input) {
    if (!g || g->position || delay>=g->count || input>=g->count ||
        g->nodes[delay].type!=DELAY) return false;
    g->nodes[delay].delay.input=input;
    return true;
}

static void tick(dg_graph *g, double voltage) {
    node *nodes=g->nodes;
    nodes[DG_INPUT].value=voltage;
    for (size_t i=1; i<g->count; ++i) {
        node *n=&nodes[i];
        switch(n->type) {
            case INPUT: break;
            case SINE:
                n->value=n->sine.peak*sin(tau*n->sine.phase);
                n->sine.phase+=n->sine.step;
                if (n->sine.phase>=1) n->sine.phase-=1;
                break;
            case NOISE:
                n->noise.state=1664525u*n->noise.state+1013904223u;
                n->value=n->noise.peak*(n->noise.state * 0x1p-31 - 1);
                break;
            case MIX:
                n->value=n->mix.ga*nodes[n->mix.a].value+n->mix.gb*nodes[n->mix.b].value;
                break;
            case RC:
                n->value+=n->rc.alpha*(nodes[n->rc.input].value-n->value);
                break;
            case DELAY:
                n->value=n->delay.buffer[n->delay.head];
                break;
        }
    }
    // Read every delay before committing any new values, including feedback edges.
    for (size_t i=1; i<g->count; ++i) {
        node *n=&nodes[i];
        if (n->type!=DELAY) continue;
        n->delay.buffer[n->delay.head]=nodes[n->delay.input].value;
        if (++n->delay.head==n->delay.size) n->delay.head=0;
    }
}

bool dg_render(dg_graph *g, const double *input, size_t count,
               const dg_probe *probes, size_t probe_count) {
    if (!g || count>UINT64_MAX-g->position || count>SIZE_MAX/sizeof(double) ||
        (probe_count && !probes) || probe_count>SIZE_MAX/sizeof(*probes)) return false;
    for (size_t p=0; p<probe_count; ++p)
        if (probes[p].node>=g->count || (count && !probes[p].samples)) return false;
    if (input)
        for (size_t i=0; i<count; ++i)
            if (!isfinite(input[i])) return false;
    for (size_t i=0; i<count; ++i) {
        tick(g,input ? input[i] : 0);
        for (size_t p=0; p<probe_count; ++p)
            probes[p].samples[i]=g->nodes[probes[p].node].value;
    }
    g->position+=count;
    return true;
}
