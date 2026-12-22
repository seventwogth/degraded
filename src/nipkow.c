#include "degraded/nipkow.h"

#include <math.h>
#include <stdlib.h>

static const double pi=3.14159265358979323846;
enum { RINGS=12, SECTORS=48, POINTS=RINGS*SECTORS };

struct dg_nipkow {
    const double *source;
    uint64_t sample;
    double step,offset,alpha,level,area;
    double dx[POINTS],dy[POINTS],weight[POINTS];
};

dg_nipkow *dg_nipkow_create(dg_nipkow_config c,const double *source) {
    if (!(c.rpm>=600 && c.rpm<=900 && c.phase>=-30 && c.phase<=30 &&
          c.diameter_mm>=.2 && c.diameter_mm<=.7 &&
          (c.cutoff_hz==0 || (c.cutoff_hz>=1 && c.cutoff_hz<=DG_NIPKOW_RATE/2)))) return NULL;
    if (source) {
        for (size_t i=0;i<DG_NIPKOW_PIXELS;i++)
            if (!(source[i]>=0 && source[i]<=1)) return NULL;
    }
    dg_nipkow *d=calloc(1,sizeof(*d));
    if (!d) return NULL;
    d->source=source;
    d->step=c.rpm*DG_NIPKOW_HOLES/(60*DG_NIPKOW_RATE);
    d->offset=c.phase;
    d->alpha=c.cutoff_hz ? -expm1(-2*pi*c.cutoff_hz/DG_NIPKOW_RATE) : 1;
    double radius=.5*c.diameter_mm;
    d->area=pi*radius*radius;
    // Equal-width annuli. Average r² exactly on each, with weights proportional
    // to annular area. Stagger angular samples on successive rings.
    for (int i=0;i<POINTS;i++) {
        int ring=i/SECTORS;
        double r=10*radius*sqrt(ring*ring+ring+.5)/RINGS;
        d->weight[i]=(2*ring+1.)/(RINGS*POINTS);
        double a=2*pi*(i%SECTORS+.5*(ring%2))/SECTORS;
        d->dx[i]=r*cos(a);
        d->dy[i]=r*sin(a);
    }
    return d;
}

void dg_nipkow_destroy(dg_nipkow *d) {
    free(d);
}

double dg_nipkow_phase(const dg_nipkow *d) {
    return d->offset+d->sample*d->step;
}

dg_nipkow_spot dg_nipkow_next(const dg_nipkow *d) {
    double s=dg_nipkow_phase(d)+.5*d->step;
    double pitch=floor(s);
    int hole=(int)fmod(pitch,DG_NIPKOW_HOLES);
    if (hole<0) hole+=DG_NIPKOW_HOLES;
    // The next hole cannot reach the window before this one leaves it.
    double angle=(s-pitch-.5)*(2*pi/DG_NIPKOW_HOLES);
    double radius=245.15-.7*hole;
    return (dg_nipkow_spot){(unsigned)hole,radius*cos(angle)-223.3,22.4-radius*sin(angle)};
}

// The same bilinear weights gather incident light and distribute emitted light.
// Beyond the rectangular stop light is zero. Do not renormalise clipped holes.
static double aperture(const dg_nipkow *d,double *screen,double dose) {
    dg_nipkow_spot p=dg_nipkow_next(d);
    double cx=10*p.x_mm-.5,cy=10*p.y_mm-.5,sum=0;
    for (int j=0;j<POINTS;j++) {
        double x=cx+d->dx[j],y=cy+d->dy[j];
        int ix=(int)floor(x),iy=(int)floor(y);
        double u=x-ix,v=y-iy;
        for (int b=0;b<2;b++) {
            if ((unsigned)(iy+b)>=DG_NIPKOW_HEIGHT) continue;
            for (int a=0;a<2;a++) {
                if ((unsigned)(ix+a)>=DG_NIPKOW_WIDTH) continue;
                size_t k=(size_t)(iy+b)*DG_NIPKOW_WIDTH+(ix+a);
                double weight=d->weight[j]*(a?u:1-u)*(b?v:1-v);
                if (screen) screen[k]+=dose*weight;
                else sum+=d->source[k]*weight;
            }
        }
    }
    return sum;
}

static double filter(dg_nipkow *d,double input) {
    d->level+=d->alpha*(input-d->level);
    return d->level;
}

bool dg_nipkow_transmit(dg_nipkow *d,double *volts,size_t count) {
    if (!d || !d->source || !volts || count>SIZE_MAX/sizeof(*volts) ||
        count>UINT64_MAX-d->sample) return false;
    // 10 W/m², 0.33 A/W and 1 MOhm. The mm² and MOhm factors cancel.
    double gain=10*.33*d->area;
    for (size_t i=0;i<count;i++,d->sample++)
        volts[i]=filter(d,gain*aperture(d,NULL,0));
    return true;
}

bool dg_nipkow_receive(dg_nipkow *d,const double *volts,size_t count,double *exposure) {
    if (!d || d->source || !volts || !exposure || count>SIZE_MAX/sizeof(*volts) ||
        count>UINT64_MAX-d->sample) return false;
    for (size_t i=0;i<count;i++) if (!isfinite(volts[i])) return false;
    // Total dose in cell areas times seconds. Lamp reaches white at 1 V.
    double dose=d->area/(.01*DG_NIPKOW_RATE);
    for (size_t i=0;i<count;i++,d->sample++) {
        double v=volts[i];
        double light=filter(d,v<0 ? 0 : v>1 ? 1 : v);
        if (light>0) aperture(d,exposure,dose*light);
    }
    return true;
}
