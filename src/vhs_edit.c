#include "vhs_internal.h"
#include "degraded/magnetic.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

vhs_span *vhs_span_create(size_t start,size_t count,size_t layers) {
    if (layers<2 || layers>UINT16_MAX || layers>(SIZE_MAX-sizeof(vhs_span))/sizeof(vhs_layer))
        return NULL;
    vhs_span *s=calloc(1,sizeof(*s)+layers*sizeof(vhs_layer));
    if (s) { s->start=start; s->count=count; s->layers=layers; }
    return s;
}

void vhs_spans_destroy(vhs_span *s) {
    while (s) {
        vhs_span *next=s->next;
        for (size_t k=0;k<s->layers;++k) free(s->layer[k].points);
        free(s);
        s=next;
    }
}

// Measure the loss of contrast between two opposite saturated histories
// through the common Preisach model. The AC remanence shared by the two
// cells is DC and is outside both stored VHS bands.
static uint16_t switched(double peak) {
    dg_magnetic_cell a={0},b={0};
    double positive=dg_magnetic_expose(&a,3,0,1);
    double negative=dg_magnetic_expose(&b,-3,0,1);
    double x=dg_magnetic_expose(&a,0,fmin(3,peak),16);
    double y=dg_magnetic_expose(&b,0,fmin(3,peak),16);
    return (uint16_t)lround(UINT16_MAX*(1-(x-y)/(positive-negative)));
}

// Project coherent bands only once per edit/load. Further edits read the
// populations, never the rounded mixture. All integer sums fit in 32 bits.
static int16_t average(int32_t sum) {
    return (int16_t)((sum+(sum<0 ? -32767 : 32767))/65535);
}

void vhs_project(dg_vhs_tape *t,const vhs_span *s) {
    for (size_t j=0;j<s->count;++j) {
        int32_t i=0,q=0,u=0,v=0,prior=0;
        for (size_t k=0;k<s->layers;++k) {
            const vhs_layer *layer=s->layer+k;
            int32_t w=layer->limit-prior;
            prior=layer->limit;
            if (!layer->points) continue;
            const vhs_point *p=layer->points+j;
            i+=w*p->i; q+=w*p->q; u+=w*p->u; v+=w*p->v;
        }
        t->point[s->start+j]=(vhs_point){average(i),average(q),average(u),average(v)};
    }
}

typedef struct { vhs_span *first,*last; } chain;

// Construct a piece of the replacement list. Limit 0 keeps the whole
// existing stack. Saturation needs only a plain waveform, handled later.
static bool piece(chain *list,const dg_vhs_tape *t,const vhs_span *old,
                  size_t start,size_t end,uint16_t limit,const vhs_point *input) {
    if (start>=end || limit==UINT16_MAX) return true;
    vhs_layer plain={UINT16_MAX,t->point+start};
    const vhs_layer *layer=old ? old->layer : &plain;
    size_t n=old ? old->layers : 1;
    size_t offset=old ? start-old->start : 0;
    while (layer->limit<=limit) { ++layer; --n; }
    vhs_span *s=vhs_span_create(start,end-start,n+(limit!=0));
    if (!s) return false;
    if (list->last) list->last->next=s;
    else list->first=s;
    list->last=s;
    for (size_t k=0;k<s->layers;++k) {
        const vhs_point *data;
        if (!k && limit) {
            s->layer[k].limit=limit;
            data=input;
        } else {
            s->layer[k].limit=layer->limit;
            data=layer->points ? layer->points+offset : NULL;
            ++layer;
        }
        if (data) {
            size_t bytes=s->count*sizeof(*data);
            s->layer[k].points=malloc(bytes);
            if (!s->layer[k].points) return false;
            memcpy(s->layer[k].points,data,bytes);
        }
    }
    return true;
}

static bool apply(dg_vhs_tape *t,size_t start,size_t count,const vhs_point *input,uint16_t limit) {
    if (!limit) return true;
    size_t end=start+count,at=start;
    vhs_span **link=&t->spans;
    while (*link && (*link)->start+(*link)->count<=start) link=&(*link)->next;
    vhs_span *s=*link;
    chain list={0};
    // Allocate before modifying anything, including for overlapping transfers.
    while (at<end) {
        const vhs_point *wave=input ? input+(at-start) : NULL;
        if (!s || at<s->start) {
            size_t stop=s && s->start<end ? s->start : end;
            if (!piece(&list,t,NULL,at,stop,limit,wave)) goto fail;
            at=stop;
        } else {
            size_t right=s->start+s->count,stop=right<end ? right : end;
            if (!piece(&list,t,s,s->start,at,0,NULL) ||
                !piece(&list,t,s,at,stop,limit,wave) ||
                !piece(&list,t,s,stop,right,0,NULL)) goto fail;
            at=stop;
            s=s->next;
        }
    }
    if (limit==UINT16_MAX) {
        if (input) memmove(t->point+start,input,count*sizeof(*input));
        else memset(t->point+start,0,count*sizeof(*t->point));
    } else {
        for (vhs_span *p=list.first;p;p=p->next) vhs_project(t,p);
    }
    while (*link!=s) {
        vhs_span *before=*link;
        *link=before->next;
        before->next=NULL;
        vhs_spans_destroy(before);
    }
    if (list.last) {
        list.last->next=s;
        *link=list.first;
    }
    return true;
fail:
    vhs_spans_destroy(list.first);
    return false;
}

static bool range(const dg_vhs_tape *t,size_t start,size_t count) {
    return t && count && start<t->count && count<=t->count-start;
}

bool dg_vhs_erase(dg_vhs_tape *t,size_t start,size_t count,double peak) {
    return range(t,start,count) && peak>=0 && isfinite(peak) &&
           apply(t,start,count,NULL,switched(peak));
}

enum { FRAME=2*DG_PAL_FIELD };

// Accept synchronised PAL recordings with the same head parity. Keep
// the original reference blanking and physical damage on the destination.
static bool aligned(const dg_vhs_tape *t) {
    for (size_t j=0;j<t->lines;++j) {
        const vhs_line *l=t->line+j;
        if (l->origin%FRAME!=(l->field%2 ? 0 : DG_PAL_FIELD)) return false;
    }
    return true;
}

static int16_t rotate(double x) {
    return (int16_t)lround(fmax(INT16_MIN,fmin(INT16_MAX,x)));
}

bool dg_vhs_overwrite(dg_vhs_tape *t,size_t start,const dg_vhs_tape *source,
                      size_t from,size_t count,double peak) {
    if (!range(t,start,count) || !range(source,from,count) || !(peak>=0) || !isfinite(peak) ||
        start%FRAME!=from%FRAME || !aligned(t) || !aligned(source)) return false;
    uint16_t limit=switched(peak);
    if (!limit) return true;
    const vhs_point *input=source->point+from;
    // The colour-under oscillator advances by 1/8 turn per 625 lines.
    // FM phase is free at a splice. Preserve any phase jump so that the
    // discriminator can respond to the actual carrier discontinuity.
    unsigned eighths=(unsigned)((start/FRAME%8+8-from/FRAME%8)%8);
    if (!eighths) return apply(t,start,count,input,limit);
    double c=cos(turn*eighths/8),s=sin(turn*eighths/8);
    vhs_point *rotated=malloc(count*sizeof(*rotated));
    if (!rotated) return false;
    for (size_t j=0;j<count;++j) {
        vhs_point p=input[j];
        rotated[j]=(vhs_point){p.i,p.q,rotate(c*p.u-s*p.v),rotate(s*p.u+c*p.v)};
    }
    bool ok=apply(t,start,count,rotated,limit);
    free(rotated);
    return ok;
}
