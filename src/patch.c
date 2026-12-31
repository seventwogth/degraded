#include "degraded/patch.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    dg_port_info info;
    dg_operator op;
    size_t input[2],slot,history;
    double alpha;
} instruction;

struct dg_patch {
    uint64_t id;
    instruction *nodes;
    size_t count,capacity;
    char error[192];
    char *cycle;
};

struct dg_plan {
    uint64_t id;
    instruction *nodes;
    size_t count,inputs,storage,delays;
    size_t *order;
};

typedef struct {
    size_t head,feed;
    uint32_t random;
} memory;

struct dg_runtime {
    const dg_plan *plan;
    memory *memory;
    double *data;
    uint64_t position;
};

dg_patch *dg_patch_create(void) {
    static _Atomic uint64_t next=1;
    dg_patch *p=calloc(1,sizeof(*p));
    if (p) p->id=atomic_fetch_add(&next,1);
    return p;
}

void dg_patch_destroy(dg_patch *p) {
    if (!p) return;
    free(p->cycle);
    free(p->nodes);
    free(p);
}

const char *dg_patch_error(const dg_patch *p) { return p->cycle ? p->cycle : p->error; }

static bool valid(dg_port_spec s,dg_operator op) {
    if (!s.clock_id || !s.channels || !s.rate_hz || !isfinite(s.low) || !isfinite(s.high) ||
        s.low>=s.high || (unsigned)s.unit>DG_YUV_VOLTS ||
        (s.unit==DG_YUV_VOLTS && s.channels!=3)) return false;
    switch (op.kind) {
        case DG_SOURCE: case DG_SINK: return true;
        case DG_SUM: return isfinite(op.gain.a) && isfinite(op.gain.b);
        case DG_RANDOM: return isfinite(op.noise.peak) && op.noise.peak>=0 &&
                               -op.noise.peak>=s.low && op.noise.peak<=s.high;
        case DG_RC: {
            double tau=op.rc.ohms*op.rc.farads*s.rate_hz;
            return s.unit==DG_VOLTS && op.rc.ohms>0 && op.rc.farads>0 && tau>0 && isfinite(tau);
        }
        case DG_MEMORY: return op.delay && op.delay<=SIZE_MAX/sizeof(double)/s.channels;
        default: return false;
    }
}

dg_port dg_patch_add(dg_patch *p,const char *name,dg_port_spec s,dg_operator op) {
    free(p->cycle);
    p->cycle=NULL;
    instruction n={.op=op,.input={SIZE_MAX,SIZE_MAX}};
    if (!name || !*name || strlen(name)>=sizeof n.info.name || !valid(s,op)) {
        snprintf(p->error,sizeof p->error,"invalid port or operator: %.47s",name ? name : "(unnamed)");
        return (dg_port){0};
    }
    for (size_t i=0;i<p->count;++i) if (!strcmp(name,p->nodes[i].info.name)) {
        snprintf(p->error,sizeof p->error,"duplicate port: %s",name);
        return (dg_port){0};
    }
    if (p->count==p->capacity) {
        size_t cap=p->capacity ? 2*p->capacity : 8;
        instruction *a=cap<=SIZE_MAX/sizeof(*a) ? realloc(p->nodes,cap*sizeof(*a)) : NULL;
        if (!a) {
            snprintf(p->error,sizeof p->error,"cannot allocate port: %s",name);
            return (dg_port){0};
        }
        p->nodes=a;
        p->capacity=cap;
    }
    strcpy(n.info.name,name);
    n.info.spec=s;
    n.info.version=1;
    n.info.kind=op.kind;
    n.info.inputs=op.kind==DG_SUM ? 2 : (op.kind==DG_SOURCE || op.kind==DG_RANDOM ? 0 : 1);
    if (op.kind==DG_MEMORY) n.info.history=n.info.latency=op.delay;
    if (op.kind==DG_RC) {
        n.info.history=1;
        n.alpha=-expm1(-1/(op.rc.ohms*op.rc.farads*s.rate_hz));
    }
    p->nodes[p->count]=n;
    return (dg_port){p->id,p->count++};
}

static instruction *lookup(dg_patch *p,dg_port id) {
    return id.owner==p->id && id.index<p->count ? p->nodes+id.index : NULL;
}

bool dg_patch_connect(dg_patch *p,dg_port from,dg_port to,unsigned inlet) {
    free(p->cycle);
    p->cycle=NULL;
    instruction *a=lookup(p,from),*b=lookup(p,to);
    const char *why=NULL;
    if (!a || !b) why="foreign or invalid port";
    else if (a->info.kind==DG_SINK || inlet>=b->info.inputs) why="direction";
    else if (b->input[inlet]!=SIZE_MAX) why="already connected";
    else {
        dg_port_spec x=a->info.spec,y=b->info.spec;
        if (x.unit!=y.unit) why="units";
        else if (x.clock_id!=y.clock_id || x.rate_hz!=y.rate_hz) why="clock";
        else if (x.channels!=y.channels) why="channels";
        else if (x.low<y.low || x.high>y.high) why="range";
    }
    if (why) {
        snprintf(p->error,sizeof p->error,"%s.out -> %s.%s: %s",
                 a ? a->info.name : "<foreign>",b ? b->info.name : "<foreign>",
                 inlet==0 ? "a" : inlet==1 ? "b" : "?",why);
        return false;
    }
    b->input[inlet]=from.index;
    return true;
}

void dg_plan_destroy(dg_plan *plan) {
    if (!plan) return;
    free(plan->nodes);
    free(plan->order);
    free(plan);
}

// Walk dependencies iteratively. Each stack frame points at the inlet
// currently being resolved. A back edge closes an instantaneous cycle.
typedef struct { size_t node; unsigned inlet; } frame;

static void cycle_path(dg_patch *p,const frame *stack,size_t depth,size_t target) {
    size_t first=0;
    while (stack[first].node!=target) ++first;
    const size_t per_port=sizeof(p->nodes->info.name)+8;
    size_t bytes=96+(depth-first)*per_port;
    p->cycle=malloc(bytes);
    if (!p->cycle) {
        strcpy(p->error,"cannot allocate cycle diagnostic");
        return;
    }
    size_t used=snprintf(p->cycle,bytes,"instantaneous cycle: %s.out",p->nodes[target].info.name);
    while (depth>first) {
        frame f=stack[--depth];
        used+=snprintf(p->cycle+used,bytes-used," -> %s.%c",p->nodes[f.node].info.name,'a'+f.inlet);
    }
}

static bool schedule(dg_patch *p,dg_plan *q) {
    enum { UNSEEN, ACTIVE, READY };
    unsigned char *state=calloc(q->count,sizeof(*state));
    frame *stack=malloc(q->count*sizeof(*stack));
    bool ok=false;
    if (!state || !stack) {
        strcpy(p->error,"cannot allocate schedule");
        goto done;
    }
    // Delay outputs are available at the start of the tick. Writers
    // still run, but the corresponding rings are committed together.
    for (size_t i=0;i<q->count;++i) if (q->nodes[i].op.kind==DG_MEMORY) {
        q->order[q->delays++]=i;
        state[i]=READY;
    }
    size_t count=q->delays;
    for (size_t i=0;i<q->count;++i) {
        if (state[i]==READY) continue;
        size_t depth=1;
        stack[0]=(frame){i,0};
        state[i]=ACTIVE;
        while (depth) {
            frame *f=&stack[depth-1];
            const instruction *n=&q->nodes[f->node];
            if (f->inlet==n->info.inputs) {
                state[f->node]=READY;
                q->order[count++]=f->node;
                --depth;
                continue;
            }
            size_t input=n->input[f->inlet];
            if (state[input]==ACTIVE) {
                cycle_path(p,stack,depth,input);
                goto done;
            }
            if (state[input]==READY) ++f->inlet;
            else {
                state[input]=ACTIVE;
                stack[depth++]=(frame){input,0};
            }
        }
    }
    ok=true;
done:
    free(state);
    free(stack);
    return ok;
}

dg_plan *dg_patch_compile(dg_patch *p) {
    free(p->cycle);
    p->cycle=NULL;
    if (!p->count) { strcpy(p->error,"empty patch"); return NULL; }
    dg_plan *q=calloc(1,sizeof(*q));
    if (!q) goto allocation;
    q->count=p->count;
    q->id=p->id;
    q->nodes=malloc(q->count*sizeof(*q->nodes));
    q->order=malloc(q->count*sizeof(*q->order));
    if (!q->nodes || !q->order) goto allocation;
    memcpy(q->nodes,p->nodes,q->count*sizeof(*q->nodes));
    dg_port_spec base=q->nodes[0].info.spec;
    for (size_t i=0;i<q->count;++i) {
        instruction *n=q->nodes+i;
        if (n->info.spec.clock_id!=base.clock_id || n->info.spec.rate_hz!=base.rate_hz) {
            snprintf(p->error,sizeof p->error,"%s and %s: multiple clocks require a bridge",
                     q->nodes[0].info.name,n->info.name);
            goto fail;
        }
        if (n->info.kind==DG_SOURCE) ++q->inputs;
        for (unsigned j=0;j<n->info.inputs;++j) if (n->input[j]==SIZE_MAX) {
            snprintf(p->error,sizeof p->error,"%s.%c: unconnected",n->info.name,'a'+j);
            goto fail;
        }
        size_t lanes=n->info.spec.channels;
        size_t length=n->info.kind==DG_MEMORY ? n->op.delay : 0;
        if ((SIZE_MAX/sizeof(double)-q->storage)/lanes<=length) goto allocation;
        n->slot=q->storage;
        n->history=n->slot+lanes;
        q->storage+=lanes*(1+length);
    }
    if (!schedule(p,q)) goto fail;
    p->error[0]=0;
    return q;
allocation:
    strcpy(p->error,"cannot allocate plan");
fail:
    dg_plan_destroy(q);
    return NULL;
}

const dg_port_info *dg_plan_info(const dg_plan *q,dg_port id) {
    return id.owner==q->id && id.index<q->count ? &q->nodes[id.index].info : NULL;
}

void dg_runtime_destroy(dg_runtime *s) {
    if (!s) return;
    free(s->memory);
    free(s->data);
    free(s);
}

void dg_runtime_reset(dg_runtime *s) {
    memset(s->data,0,s->plan->storage*sizeof(double));
    memset(s->memory,0,s->plan->count*sizeof(memory));
    for (size_t i=0;i<s->plan->count;++i) {
        const instruction *n=s->plan->nodes+i;
        if (n->info.kind==DG_RANDOM) s->memory[i].random=n->op.noise.seed;
    }
    s->position=0;
}

dg_runtime *dg_runtime_create(const dg_plan *q) {
    if (!q) return NULL;
    dg_runtime *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    s->plan=q;
    s->memory=calloc(q->count,sizeof(memory));
    s->data=calloc(q->storage,sizeof(double));
    if (!s->memory || !s->data) { dg_runtime_destroy(s); return NULL; }
    dg_runtime_reset(s);
    return s;
}

uint64_t dg_runtime_position(const dg_runtime *s) { return s->position; }

static void execute(dg_runtime *s,size_t i,const dg_feed *feeds,size_t frame) {
    const instruction *nodes=s->plan->nodes,*n=nodes+i;
    memory *m=s->memory+i;
    size_t lanes=n->info.spec.channels;
    double *out=s->data+n->slot;
    const double *a=n->info.inputs ? s->data+nodes[n->input[0]].slot : NULL;
    const double *b=n->info.inputs==2 ? s->data+nodes[n->input[1]].slot : NULL;
    for (size_t k=0;k<lanes;++k) {
        switch (n->info.kind) {
            case DG_SOURCE: out[k]=feeds[m->feed].samples[frame*lanes+k]; break;
            case DG_SINK: out[k]=a[k]; break;
            case DG_SUM: out[k]=n->op.gain.a*a[k]+n->op.gain.b*b[k]; break;
            case DG_RANDOM:
                m->random=1664525u*m->random+1013904223u;
                out[k]=n->op.noise.peak*(m->random*0x1p-31-1);
                break;
            case DG_RC: out[k]+=n->alpha*(a[k]-out[k]); break;
            case DG_MEMORY: out[k]=s->data[n->history+m->head*lanes+k]; break;
        }
    }
}

static void commit_delay(dg_runtime *s,size_t i) {
    const instruction *nodes=s->plan->nodes,*n=nodes+i;
    memory *m=s->memory+i;
    size_t lanes=n->info.spec.channels;
    memcpy(s->data+n->history+m->head*lanes,s->data+nodes[n->input[0]].slot,
           lanes*sizeof(double));
    if (++m->head==n->op.delay) m->head=0;
}

bool dg_patch_process(dg_runtime *s,size_t frames,const dg_feed *feeds,size_t inputs,
                      const dg_tap *taps,size_t outputs) {
    const dg_plan *q=s->plan;
    if (inputs!=q->inputs || (inputs && !feeds) || (outputs && !taps) ||
        frames>UINT64_MAX-s->position || outputs>SIZE_MAX/sizeof(*taps)) return false;
    for (size_t i=0;i<inputs;++i) {
        const dg_port_info *n=dg_plan_info(q,feeds[i].port);
        if (!n || n->kind!=DG_SOURCE || (frames && !feeds[i].samples) ||
            frames>SIZE_MAX/sizeof(double)/n->spec.channels) return false;
        for (size_t j=0;j<i;++j) if (feeds[j].port.index==feeds[i].port.index) return false;
        for (size_t j=0;j<frames*n->spec.channels;++j) if (!isfinite(feeds[i].samples[j])) return false;
    }
    for (size_t i=0;i<outputs;++i) {
        const dg_port_info *n=dg_plan_info(q,taps[i].port);
        if (!n || (frames && !taps[i].samples) ||
            frames>SIZE_MAX/sizeof(double)/n->spec.channels) return false;
    }
    for (size_t i=0;i<inputs;++i) s->memory[feeds[i].port.index].feed=i;
    for (size_t t=0;t<frames;++t) {
        for (size_t j=0;j<q->count;++j) execute(s,q->order[j],feeds,t);
        for (size_t j=0;j<q->delays;++j) commit_delay(s,q->order[j]);
        for (size_t j=0;j<outputs;++j) {
            const instruction *n=q->nodes+taps[j].port.index;
            size_t lanes=n->info.spec.channels;
            memcpy(taps[j].samples+t*lanes,s->data+n->slot,lanes*sizeof(double));
        }
    }
    s->position+=frames;
    return true;
}
