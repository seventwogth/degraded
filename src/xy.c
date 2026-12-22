#include "degraded/xy.h"
#include "degraded/display.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { SIDE=DG_XY_SIZE, MAX_RADIUS=16 };

struct dg_xy {
    double dt,decay,alpha,exponent;
    int radius;
    size_t remaining;
    double x,y;
    bool positioned;
    double *dose,*light;
    double stored[DG_XY_PIXELS];
};

dg_xy *dg_xy_create(dg_xy_config c) {
    if (!(c.rate>=8000 && c.rate<=192000 && c.decay_s>=1e-6 && c.decay_s<=10 &&
          c.sigma_px>=.6 && c.sigma_px<=4 &&
          (c.bandwidth_hz==0 || (c.bandwidth_hz>=1 && c.bandwidth_hz<=.5*c.rate)))) return NULL;
    dg_xy *d=calloc(1,sizeof(*d));
    if (!d) return NULL;
    d->dt=1./c.rate;
    d->decay=c.decay_s;
    d->alpha=c.bandwidth_hz ? -expm1(-6.283185307179586*c.bandwidth_hz*d->dt) : 1;
    d->exponent=-.5/(c.sigma_px*c.sigma_px);
    d->radius=(int)ceil(4*c.sigma_px);
    return d;
}

void dg_xy_destroy(dg_xy *d) {
    free(d);
}

size_t dg_xy_remaining(const dg_xy *d) {
    return d ? d->remaining : 0;
}

bool dg_xy_begin(dg_xy *d,size_t count,double *dose,double *light) {
    if (!d || d->remaining || !count || !dose || !light || dose==light) return false;
    d->remaining=count;
    d->dose=dose;
    d->light=light;
    memset(dose,0,DG_XY_PIXELS*sizeof(*dose));
    double fraction=dg_phosphor(0,count*d->dt,d->decay);
    for (int i=0;i<DG_XY_PIXELS;i++) {
        light[i]=d->stored[i]*fraction;
        d->stored[i]-=light[i];
    }
    return true;
}

// Normalise over the full footprint, before any part outside the screen is lost.
static int weights(const dg_xy *d,double x,double *w) {
    int first=(int)floor(x+.5)-d->radius;
    double sum=0;
    for (int i=0;i<=2*d->radius;i++) {
        double distance=first+i-x;
        w[i]=exp(d->exponent*distance*distance);
        sum+=w[i];
    }
    for (int i=0;i<=2*d->radius;i++) w[i]/=sum;
    return first;
}

static void spot(dg_xy *d,double x,double y,double dose,double stored) {
    double wx[2*MAX_RADIUS+1],wy[2*MAX_RADIUS+1];
    int left=weights(d,x,wx),top=weights(d,y,wy);
    for (int j=0;j<=2*d->radius;j++) {
        if ((unsigned)(top+j)>=SIDE) continue;
        for (int i=0;i<=2*d->radius;i++) {
            if ((unsigned)(left+i)>=SIDE) continue;
            int index=(top+j)*SIDE+left+i;
            double w=wx[i]*wy[j];
            d->dose[index]+=w*dose;
            d->light[index]+=w*(dose-stored);
            d->stored[index]+=w*stored;
        }
    }
}

static void segment(dg_xy *d,double x,double y,double current) {
    double dx=x-d->x,dy=y-d->y;
    // At most half a pixel of motion per integration point, including fast flybacks.
    int steps=(int)ceil(2*hypot(dx,dy));
    if (!steps) steps=1;
    double h=d->dt/steps,after=(d->remaining-1)*d->dt;
    // Integrate the exponential analytically for uniform excitation over h.
    // Work backwards in time within the interval to avoid positive exponentials.
    double stored=current*d->decay*dg_phosphor(0,h,d->decay)*exp(-after/d->decay);
    double retain=exp(-h/d->decay);
    for (int j=steps-1;j>=0;j--) {
        double t=(j+.5)/steps;
        spot(d,d->x+t*dx,d->y+t*dy,current*h,stored);
        stored*=retain;
    }
}

bool dg_xy_draw(dg_xy *d,const double *xy,const double *z,size_t count) {
    if (!d || count>d->remaining || (!xy && z) || count>SIZE_MAX/(2*sizeof(double))) return false;
    if (xy) {
        for (size_t i=0;i<count;i++)
            if (!(fabs(xy[2*i])<=2 && fabs(xy[2*i+1])<=2) ||
                (z && !(z[i]>=0 && z[i]<=1))) return false;
        for (size_t i=0;i<count;i++,d->remaining--) {
            double x=(SIDE-1)*.5+SIDE*.5*xy[2*i];
            double y=(SIDE-1)*.5-SIDE*.5*xy[2*i+1];
            if (!d->positioned) {
                d->x=x;
                d->y=y;
                d->positioned=true;
            } else if (d->alpha<1) {
                x=d->x+d->alpha*(x-d->x);
                y=d->y+d->alpha*(y-d->y);
            }
            if (!z || z[i]>0) segment(d,x,y,z ? z[i] : 1);
            d->x=x;
            d->y=y;
        }
    } else d->remaining-=count;
    if (!d->remaining) d->light=d->dose=NULL;
    return true;
}
