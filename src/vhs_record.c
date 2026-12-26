#include "vhs_internal.h"
#include "degraded/magnetic.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

enum { LEVELS=128, PHASES=32 };
typedef struct {
    const double *input;
    dg_vhs_tape *tape;
    components signal;
    double luma[2*RADIUS+1],color[2*RADIUS+1],scratch[W+2*RADIUS];
    double fm,y_gain[LEVELS+1],c_gain[LEVELS+1];
    size_t position,blank;
} writer;

void dg_vhs_destroy(dg_vhs_tape *t) {
    if (!t) return;
    vhs_spans_destroy(t->spans);
    free(t->line);
    free(t->blank);
    free(t->point);
    free(t);
}

size_t dg_vhs_count(const dg_vhs_tape *t) { return t ? t->count : 0; }

bool vhs_valid_medium(const dg_vhs_tape *t) {
    const dg_vhs_scar *s=&t->scar;
    return t->map<=MAP_CLUSTERED && t->dropouts>=0 && t->dropouts<=10 &&
        s->radius_mm>=0 && s->radius_mm<=12.65 && isfinite(s->x_mm) &&
        s->x_mm>=0 && s->y_mm>=0 && s->y_mm<=12.65;
}

// Validate timing before using any recorded address, including those
// supplied by a file. A partial stream can lack some picture lines.
bool vhs_layout(const dg_vhs_tape *t,size_t *blank) {
    size_t end=0,active=0;
    if (!t->lines || t->count<ACTIVE+W) return false;
    for (size_t i=0;i<t->lines;++i) {
        const vhs_line *l=t->line+i;
        if (l->field<1 || l->field>8 || l->number<1 || l->number>625 ||
            dg_pal625_row(l->number-1)<0 || l->sign< -1 || l->sign>1 ||
            !isfinite(l->burst_rad) || fabs(l->burst_rad)>turn ||
            !(l->burst_v>=0 && l->burst_v<=FLT_MAX) ||
            l->start<end || l->start>t->count-ACTIVE-W || l->origin>l->start ||
            l->origin/DG_PAL_FIELD>UINT32_MAX) return false;
        if (i) {
            const vhs_line *previous=l-1;
            if (l->origin==previous->origin) {
                if (l->field!=previous->field) return false;
            } else if (l->origin<end) return false;
        }
        uint64_t dt=l->start-l->origin;
        unsigned second=l->field%2==0;
        if (dt>=DG_PAL_FIELD || dt%H!=second*H/2 ||
            l->number!=(second ? 314 : 1)+dt/H) return false;
        int left,right;
        pal625_window(l->number,&left,&right);
        active+=(size_t)(right-left);
        end=(size_t)l->start+ACTIVE+W;
    }
    *blank=t->count-active;
    return true;
}

dg_vhs_coverage dg_vhs_inspect(const dg_vhs_tape *t) {
    dg_vhs_coverage report={0};
    if (!t) return report;
    report.picture=t->count-t->blank_count;
    report.unknown=t->count;
    size_t expected=0;
    // A single field label establishes only its own 625 half-lines.
    // Do not infer the next field from the previous one. Cap partial
    // fields at the next observed origin or end of the recording.
    for (size_t i=0;i<t->lines;) {
        const vhs_line *l=&t->line[i];
        size_t origin=(size_t)l->origin;
        do { ++i; } while (i<t->lines && t->line[i].origin==origin);
        size_t end=i<t->lines ? (size_t)t->line[i].origin : t->count;
        size_t extent=end-origin;
        if (extent>DG_PAL_FIELD) extent=DG_PAL_FIELD;
        report.unknown-=extent;
        bool second=l->field%2==0;
        size_t offset=second ? 22*H+H/2 : 22*H;
        for (unsigned row=0;row<288;++row,offset+=H) {
            int left,right;
            pal625_window((second ? 336 : 23)+row,&left,&right);
            size_t start=offset+ACTIVE+left,limit=offset+ACTIVE+right;
            if (start>=extent) break;
            expected+=(limit<extent ? limit : extent)-start;
        }
    }
    report.bypass=expected-report.picture;
    report.blanking=t->count-report.unknown-expected;
    return report;
}

static bool locate(void *context,const dg_pal_line *l) {
    dg_vhs_tape *t=context;
    if (!l->field || dg_pal625_row(l->number-1)<0) return true;
    if (t->lines>=t->count/(ACTIVE+W)) return false;
    t->line[t->lines++]=(vhs_line){l->start,l->origin,l->burst_v,l->burst_rad,
                                  l->field,l->number,l->sign};
    return true;
}

// Fundamental components of remanence for H = 2.4 cos(a) + 0.5 C cos(b).
// Integrate over the two carrier phases on fresh material. Higher harmonics
// and intermodulation products outside the two retained bands are discarded.
// Normalise the FM amplitude at grey and chroma at small signal.
static void calibrate(writer *w) {
    double c[PHASES];
    for (int i=0;i<PHASES;++i) c[i]=cos(turn*i/PHASES);
    for (int k=0;k<=LEVELS;++k) {
        double a=0,b=0,level=(double)k/LEVELS;
        for (int i=0;i<PHASES;++i) {
            for (int j=0;j<PHASES;++j) {
                dg_magnetic_cell cell={0};
                double m=dg_magnetic_expose(&cell,2.4*c[i]+.5*level*c[j],0,1);
                a+=m*c[i];
                b+=m*c[j];
            }
        }
        w->y_gain[k]=a;
        if (k) w->c_gain[k]=b/level;
    }
    double y=w->y_gain[0],chroma=w->c_gain[1];
    w->c_gain[0]=chroma;
    for (int k=0;k<=LEVELS;++k) {
        w->y_gain[k]/=y;
        w->c_gain[k]/=chroma;
    }
}

static int16_t quantise(double x) {
    return (int16_t)lround(fmax(-32767,fmin(32767,x*VHS_SCALE)));
}

static void record_point(writer *w,double drive,double u,double v,double phase) {
    double level=sqrt(u*u+v*v);
    if (level>1) { u/=level; v/=level; level=1; }
    double x=level*LEVELS;
    int k=x>=LEVELS ? LEVELS-1 : (int)x;
    double a=w->y_gain[k]+(x-k)*(w->y_gain[k+1]-w->y_gain[k]);
    double b=w->c_gain[k]+(x-k)*(w->c_gain[k+1]-w->c_gain[k]);
    w->fm+=radians_mhz*(4.1+fmax(-.3,fmin(.8,drive)));
    if (w->fm>=turn) w->fm-=turn;
    double cs=cos(phase),sn=sin(phase);
    w->tape->point[w->position++]=(vhs_point){
        quantise(a*cos(w->fm)),quantise(a*sin(w->fm)),
        quantise(b*(cs*u-sn*v)),quantise(b*(sn*u+cs*v))};
}

static void blank_until(writer *w,size_t end) {
    while (w->position<end) {
        double x=w->input[w->position];
        w->tape->blank[w->blank++]=(float)x;
        record_point(w,x,0,0,0);
    }
}

static void record_line(writer *w,const vhs_line *l) {
    int left,right;
    pal625_window(l->number,&left,&right);
    size_t start=(size_t)l->start+ACTIVE;
    blank_until(w,start+left);
    components *s=&w->signal;
    double phase=l->burst_rad-l->sign*turn*3/8;
    for (int j=0;j<W;++j) {
        double p=phase+radians_mhz*4.43361875*(ACTIVE+j);
        double x=j>=left && j<right ? w->input[start+j] : 0;
        s->y[j]=x;
        s->u[j]=l->sign ? 2*x*sin(p) : 0;
        s->v[j]=2*x*l->sign*cos(p);
    }
    pal625_filter(s->y,w->luma,w->scratch,RADIUS,true);
    pal625_filter(s->u,w->color,w->scratch,RADIUS,true);
    pal625_filter(s->v,w->color,w->scratch,RADIUS,true);
    double memory=s->y[left];
    for (int j=left;j<right;++j) {
        double y=s->y[j];
        double drive=y+.85*(y-memory);
        memory+=.16*(y-memory);
        record_point(w,drive,s->u[j],s->v[j],vhs_phase(start+j,l));
    }
}

dg_vhs_tape *dg_vhs_record(const double *input,size_t count,const dg_vhs_options *o) {
    if (!input || !o || count<ACTIVE+W || count>SIZE_MAX/sizeof(double) ||
        count>SIZE_MAX/sizeof(vhs_point) || o->profile<DG_VHS_SP || o->profile>DG_VHS_TRACKING)
        return NULL;
    for (size_t i=0;i<count;++i) if (!(fabs(input[i])<=FLT_MAX)) return NULL;
    dg_vhs_tape *t=calloc(1,sizeof(*t));
    if (!t) return NULL;
    t->count=count;
    t->seed=o->tape_seed;
    t->scar=o->scar;
    t->dropouts=o->custom_dropouts ? o->dropouts : o->profile==DG_VHS_SP ? 0 : 4./3;
    t->map=t->dropouts==0 ? MAP_CLEAN : MAP_CLUSTERED;
    if (!vhs_valid_medium(t)) goto invalid;
    t->line=malloc((count/(ACTIVE+W))*sizeof(*t->line));
    dg_pal_receiver *rx=dg_pal_receiver_create(0);
    bool ok=t->line && rx && dg_pal_decode(rx,input,input,count,locate,t);
    dg_pal_receiver_destroy(rx);
    if (!ok || !vhs_layout(t,&t->blank_count)) goto invalid;
    t->point=malloc(count*sizeof(*t->point));
    t->blank=malloc(t->blank_count*sizeof(*t->blank));
    if (!t->point || !t->blank) goto invalid;
    writer *w=calloc(1,sizeof(*w));
    if (!w) goto invalid;
    w->input=input;
    w->tape=t;
    calibrate(w);
    vhs_lowpass(w->luma,o->profile==DG_VHS_SP ? 2.95 : 2.28);
    vhs_lowpass(w->color,o->profile==DG_VHS_SP ? .48 : .32);
    for (size_t i=0;i<t->lines;++i) record_line(w,t->line+i);
    blank_until(w,count);
    free(w);
    return t;
invalid:
    dg_vhs_destroy(t);
    return NULL;
}
