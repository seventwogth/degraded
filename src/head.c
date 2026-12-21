#include "head.h"

#include <complex.h>
#include <math.h>
#include <stdlib.h>

static const double pi=3.14159265358979323846;

static double sinc(double x) {
    if (x==0) return 1;
    return sin(pi*x)/(pi*x);
}

static double skew_um(const dg_tape_head *h) {
    return h->width_um*tan(h->azimuth_deg*pi/180);
}

bool dg_head_valid(const dg_tape_head *h) {
    return h && isfinite(h->gap_um) && h->gap_um>=0 &&
           isfinite(h->spacing_um) && h->spacing_um>=0 &&
           isfinite(h->width_um) && h->width_um>=0 &&
           fabs(h->azimuth_deg)<90 && (!h->azimuth_deg || h->width_um>0) && isfinite(skew_um(h));
}

// Integrate a sinusoidal pattern over the gap and across the track.
// Keep the sign of each aperture beyond its first null.
static double response(const dg_tape_head *h,double skew,double cycles_per_mm) {
    double k=cycles_per_mm*.001;
    return exp(-2*pi*k*h->spacing_um)*sinc(k*h->gap_um)*sinc(k*skew);
}

double dg_tape_head_response(const dg_tape_head *h,double cycles_per_mm) {
    if (!dg_head_valid(h) || !isfinite(cycles_per_mm) || cycles_per_mm<0) return NAN;
    double skew=skew_um(h);
    return response(h,skew,cycles_per_mm);
}

// In-place radix-2 transform. The inverse is scaled when copying back.
static void transform(double complex *x,size_t n,int sign) {
    for (size_t i=1,j=0;i<n;++i) {
        size_t bit=n/2;
        while (j&bit) { j^=bit; bit/=2; }
        j^=bit;
        if (i<j) {
            double complex tmp=x[i];
            x[i]=x[j];
            x[j]=tmp;
        }
    }
    for (size_t half=1;half<n;half*=2) {
        double angle=sign*pi/half;
        double complex step=cos(angle)+I*sin(angle);
        for (size_t i=0;i<n;i+=2*half) {
            double complex w=1;
            for (size_t j=0;j<half;++j) {
                double complex a=x[i+j],b=x[i+j+half]*w;
                x[i+j]=a+b;
                x[i+j+half]=a-b;
                w*=step;
            }
        }
    }
}

bool dg_head_filter(const dg_tape_head *h,double length_mm,double *grid,size_t count) {
    // Extend both ends with their nearest levels. Put the periodic seam
    // at least half a track away from the material used for playback.
    size_t n=1;
    while (n/2<count) {
        if (n>SIZE_MAX/sizeof(double complex)/2) return false;
        n*=2;
    }
    double complex *x=malloc(n*sizeof(*x));
    if (!x) return false;
    size_t start=(n-count)/2;
    for (size_t i=0;i<n;++i)
        x[i]=i<start ? grid[0] : i<start+count ? grid[i-start] : grid[count-1];

    transform(x,n,-1);
    double skew=skew_um(h);
    double bin=((double)count/n)/length_mm;
    for (size_t j=0;j<=n/2;++j) {
        double gain=response(h,skew,j*bin);
        if (!isfinite(gain)) { free(x); return false; }
        x[j]*=gain;
        if (j && j<n/2) x[n-j]*=gain;
    }
    transform(x,n,1);
    for (size_t i=0;i<count;++i) grid[i]=creal(x[start+i])/n;
    free(x);
    return true;
}
