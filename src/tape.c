#include "tape_internal.h"
#include "head.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

static const double pi=3.14159265358979323846;

struct dg_tape_player {
    const dg_tape *tape;
    dg_transport drive;
    double *filtered;
    double start;
    uint64_t tick;
    size_t index;
};

static bool valid_variation(dg_speed_variation v,uint32_t rate) {
    return v.peak>=0 && v.peak<1 && isfinite(v.phase_rad) && v.hz>=0 &&
           v.hz<rate*.5 && (v.peak==0 || v.hz>0);
}

static bool valid_drive(const dg_transport *d,uint32_t rate) {
    return d && d->mm_per_s>0 && isfinite(d->mm_per_s) &&
           valid_variation(d->wow,rate) && valid_variation(d->flutter,rate) &&
           d->wow.peak+d->flutter.peak<1;
}

// Mean of a sinusoid over [0,t]. The midpoint form avoids subtracting
// two almost equal cosines at the start of a pass.
static double variation(dg_speed_variation v,double t) {
    if (!v.peak) return 0;
    double a=pi*v.hz*t;
    return v.peak*sin(a+v.phase_rad)*(a==0 ? 1 : sin(a)/a);
}

static double distance(const dg_transport *d,double t) {
    return d->mm_per_s*t*(1+variation(d->wow,t)+variation(d->flutter,t));
}

dg_tape *dg_tape_allocate(uint32_t rate,size_t count,size_t defect_count,bool magnetic) {
    if (!rate || !count || count>(SIZE_MAX-sizeof(dg_tape)-sizeof(double))/(2*sizeof(double)) ||
        (magnetic && count>SIZE_MAX/sizeof(dg_magnetic_cell)) ||
        defect_count>SIZE_MAX/sizeof(dg_tape_defect)) return NULL;
    dg_tape *t=calloc(1,sizeof(*t)+(2*count+1)*sizeof(double));
    if (!t) return NULL;
    t->rate=rate;
    t->count=count;
    t->defect_count=defect_count;
    t->mm=t->level+count;
    if (magnetic) t->cells=calloc(count,sizeof(*t->cells));
    if (defect_count) t->defects=malloc(defect_count*sizeof(*t->defects));
    if ((magnetic && !t->cells) || (defect_count && !t->defects)) {
        dg_tape_destroy(t);
        return NULL;
    }
    return t;
}

bool dg_tape_valid_mark(const dg_tape_defect *d,double end) {
    return d->center_mm>=0 && d->center_mm<=end && d->width_mm>0 &&
           isfinite(d->width_mm) && d->depth>=0 && d->depth<=1;
}

static dg_tape *make_track(uint32_t rate,const double *input,size_t count,
                           const dg_transport *drive,const dg_tape_defect *defects,
                           size_t defect_count) {
    if (!valid_drive(drive,rate) || !rate || (defect_count && !defects)) return NULL;
    double end=distance(drive,(double)count/rate);
    if (!isfinite(end) || end<=0) return NULL;
    dg_tape *t=dg_tape_allocate(rate,count,defect_count,!input);
    if (!t) return NULL;
    for (size_t i=0;i<defect_count;++i) {
        if (!dg_tape_valid_mark(defects+i,end)) goto invalid;
        t->defects[i]=defects[i];
    }
    for (size_t i=0;i<count;++i) {
        double mm=distance(drive,(double)i/rate);
        if ((input && !isfinite(input[i])) || !isfinite(mm) || (i && mm<=t->mm[i-1])) goto invalid;
        t->mm[i]=mm;
        if (input) t->level[i]=input[i];
    }
    if (end<=t->mm[count-1]) goto invalid;
    // The final sample occupies one interval too. Hold it to the end.
    t->mm[count]=end;
    return t;
invalid:
    dg_tape_destroy(t);
    return NULL;
}

dg_tape *dg_tape_record(uint32_t rate,const double *input,size_t count,
                        const dg_transport *drive,const dg_tape_defect *defects,size_t n) {
    return input ? make_track(rate,input,count,drive,defects,n) : NULL;
}

dg_tape *dg_tape_blank(uint32_t rate,size_t count,const dg_transport *drive,
                       const dg_tape_defect *defects,size_t n) {
    return make_track(rate,NULL,count,drive,defects,n);
}

void dg_tape_destroy(dg_tape *t) {
    if (!t) return;
    free(t->cells);
    free(t->defects);
    free(t);
}

double dg_tape_length_mm(const dg_tape *t) {
    return t ? t->mm[t->count] : 0;
}

uint32_t dg_tape_rate(const dg_tape *t) { return t ? t->rate : 0; }
size_t dg_tape_count(const dg_tape *t) { return t ? t->count : 0; }

// Addressed by cell so a partial edit never restarts the noise sequence.
double dg_tape_noise_at(const dg_tape *t,size_t i) {
    if (!t->noise_peak) return 0;
    uint64_t x=(uint64_t)i+((uint64_t)t->noise_seed<<32)+0x9e3779b97f4a7c15ULL;
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    return t->noise_peak*(((x^(x>>31))>>11)*0x1p-52-1);
}

bool dg_tape_add_noise(dg_tape *t,uint32_t seed,double peak) {
    if (!t || t->noise_peak || !(peak>=0) || !isfinite(peak)) return false;
    for (size_t i=0;i<t->count;++i)
        if (!isfinite(fabs(t->level[i])+peak)) return false;
    t->noise_seed=seed;
    t->noise_peak=peak;
    for (size_t i=0;i<t->count;++i) t->level[i]+=dg_tape_noise_at(t,i);
    return true;
}

static size_t first_cell(const dg_tape *t,double mm) {
    size_t lo=0,hi=t->count;
    while (lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        if (t->mm[mid]<mm) lo=mid+1;
        else hi=mid;
    }
    return lo;
}

static void expose(dg_tape *t,size_t i,double field,double peak,unsigned cycles) {
    t->level[i]=dg_magnetic_expose(t->cells+i,field,peak,cycles)+dg_tape_noise_at(t,i);
}

bool dg_tape_write(dg_tape *t,double start,const double *input,size_t count,
                   double gain,double bias,unsigned cycles) {
    if (!t || !t->cells || !(start>=0) || !input || !count || !(bias>=0) || !cycles) return false;
    size_t i=first_cell(t,start);
    if (count>t->count-i) return false;
    for (size_t j=0;j<count;++j)
        if (!isfinite(fabs(input[j]*gain)+bias)) return false;
    for (size_t j=0;j<count;++j) expose(t,i+j,input[j]*gain,bias,cycles);
    return true;
}

bool dg_tape_erase(dg_tape *t,double start,double end,double peak,unsigned cycles) {
    if (!t || !t->cells || !(start>=0 && start<end && end<=dg_tape_length_mm(t)) ||
        !(peak>=0) || !isfinite(peak) || !cycles) return false;
    size_t first=first_cell(t,start),limit=first_cell(t,end);
    for (size_t i=first;i<limit;++i) expose(t,i,0,peak,cycles);
    return first<limit;
}

dg_tape_player *dg_tape_player_create(const dg_tape *t,const dg_transport *drive) {
    if (!t || !valid_drive(drive,t->rate)) return NULL;
    double min_step=drive->mm_per_s/t->rate*(1-drive->wow.peak-drive->flutter.peak);
    if (!(min_step>0 && dg_tape_length_mm(t)/min_step<(double)UINT64_MAX)) return NULL;
    dg_tape_player *p=calloc(1,sizeof(*p));
    if (p) { p->tape=t; p->drive=*drive; }
    return p;
}

void dg_tape_player_destroy(dg_tape_player *p) {
    if (p) free(p->filtered);
    free(p);
}

bool dg_tape_seek(dg_tape_player *p,double mm) {
    if (!p || !(mm>=0 && mm<=dg_tape_length_mm(p->tape))) return false;
    size_t lo=0,hi=p->tape->count;
    while (hi-lo>1) {
        size_t mid=lo+(hi-lo)/2;
        if (p->tape->mm[mid]<=mm) lo=mid;
        else hi=mid;
    }
    p->start=mm;
    p->tick=0;
    p->index=lo;
    return true;
}

static double gain_at(const dg_tape *t,double mm) {
    double gain=1;
    for (size_t i=0;i<t->defect_count;++i) {
        const dg_tape_defect *d=t->defects+i;
        double offset=(mm-d->center_mm)/d->width_mm;
        if (fabs(offset)<.5) gain*=1-.5*d->depth*(1+cos(2*pi*offset));
    }
    return gain;
}

enum { SINC_RADIUS=32 };

// Windowed sinc for both time and distance grids. A head can require two
// interpolations, so passband droop in either direction affects the result.
// For integer j, the common sin(pi*f)/pi factor cancels on normalisation.
static double interpolate(const double *s,double f) {
    double angle=pi/SINC_RADIUS,step=2*cos(angle);
    double prev=-cos(f*angle),c=-cos((1-f)*angle);
    double sum=0,total=0,sign=1;
    for (int j=1-SINC_RADIUS;j<=SINC_RADIUS;++j) {
        // Four-term Blackman-Harris window, written as a polynomial in
        // c = cos((j-f)*pi/R) to avoid per-tap trigonometric functions.
        double window=.21747+c*(.45325+c*(.28256+.04672*c));
        double w=sign*window/(f-j);
        total+=w;
        sum+=w*s[j];
        sign=-sign;
        double next=step*c-prev;
        prev=c;
        c=next;
    }
    return sum/total;
}

static double level_at(const double *level,size_t count,size_t i,double f) {
    if (i>=count-1) return level[count-1];
    const double *s=level+i;
    if (f<=DBL_EPSILON) return s[0];
    if (f>=1) return s[1];
    if (i>=SINC_RADIUS-1 && i+SINC_RADIUS<count) return interpolate(s,f);
    // Short tracks and end regions: eight-point Lagrange, then linear.
    if (i<3 || i+4>=count) return (1-f)*s[0]+f*s[1];
    static const double weights[]={-1,7,-21,35,-35,21,-7,1};
    double total=0,sum=0;
    for (int j=-3;j<=4;++j) {
        double w=weights[j+3]/(f-j);
        total+=w;
        sum+=w*s[j];
    }
    return sum/total;
}

static double locate(const dg_tape *t,double mm,size_t *i) {
    while (*i+1<t->count && t->mm[*i+1]<=mm) ++*i;
    return (mm-t->mm[*i])/(t->mm[*i+1]-t->mm[*i]);
}

dg_tape_player *dg_tape_player_create_with_head(const dg_tape *t,const dg_transport *drive,
                                                const dg_tape_head *head) {
    if (!dg_head_valid(head)) return NULL;
    dg_tape_player *p=dg_tape_player_create(t,drive);
    if (!p || (!head->spacing_um && !head->gap_um && !head->azimuth_deg)) return p;

    // Sample the damaged track at equal distances, independently of
    // the playback motor. One average recording step per grid point.
    p->filtered=malloc(t->count*sizeof(double));
    if (!p->filtered) { dg_tape_player_destroy(p); return NULL; }
    double length=dg_tape_length_mm(t);
    for (size_t j=0,i=0;j<t->count;++j) {
        double mm=length*((double)j/t->count);
        double f=locate(t,mm,&i);
        p->filtered[j]=gain_at(t,mm)*level_at(t->level,t->count,i,f);
    }
    if (!dg_head_filter(head,length,p->filtered,t->count)) {
        dg_tape_player_destroy(p);
        return NULL;
    }
    return p;
}

size_t dg_tape_read(dg_tape_player *p,double *out,dg_tape_trace *trace,size_t count) {
    if (!p || !out) return 0;
    const dg_tape *t=p->tape;
    size_t n=0;
    while (n<count) {
        double mm=p->start+distance(&p->drive,(double)p->tick/t->rate);
        if (!(mm<dg_tape_length_mm(t))) break;
        if (p->filtered) {
            double x=(mm/dg_tape_length_mm(t))*t->count;
            size_t i=(size_t)x;
            out[n]=level_at(p->filtered,t->count,i,x-i);
        }
        if (!p->filtered || trace) {
            double f=locate(t,mm,&p->index);
            double gain=gain_at(t,mm);
            if (!p->filtered) out[n]=gain*level_at(t->level,t->count,p->index,f);
            if (trace) trace[n]=(dg_tape_trace){mm,p->index+f,gain};
        }
        ++p->tick;
        ++n;
    }
    return n;
}
