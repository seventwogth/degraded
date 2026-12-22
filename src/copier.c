#include "degraded/copier.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

static double clamp(double t) {
    return t<0 ? 0 : t>1 ? 1 : t;
}

static bool unit(double t) {
    return t>=0 && t<=1;
}

static bool valid_spot(dg_copy_spot s) {
    return unit(s.peak) && (!s.peak || (isfinite(s.x_mm) && isfinite(s.y_mm) &&
           s.sigma_mm>0 && isfinite(s.sigma_mm)));
}

static bool valid(const dg_copier *c,unsigned w,unsigned h,const double *in,double *out) {
    if (!c || !w || !h || w>INT_MAX || h>INT_MAX || h>SIZE_MAX/sizeof(double)/w ||
        !in || !out || in==out || !(c->dots_per_mm>=1 && c->dots_per_mm<=100) ||
        !(c->optics_mm>=0 && c->optics_mm*c->dots_per_mm<=8) ||
        !(c->fuse_mm>=0 && c->fuse_mm*c->dots_per_mm<=8) ||
        !unit(c->read_noise) || !unit(c->threshold) || !(c->transition>=0 && c->transition<=2) ||
        !unit(c->transfer) || !unit(c->transfer_noise) || !unit(c->texture) ||
        !unit(c->paper) || !unit(c->toner) || c->toner>c->paper ||
        !valid_spot(c->glass) || !valid_spot(c->drum) ||
        (c->drum.peak && !(c->drum_pitch_mm>0 && isfinite(c->drum_pitch_mm)))) return false;
    for (size_t i=0;i<(size_t)w*h;i++) if (!unit(in[i])) return false;
    return true;
}

// Counter-based noise. Reading, paper fibres and transfer use distinct streams.
static double noise(uint32_t seed,size_t i,unsigned stream) {
    uint64_t z=((uint64_t)seed<<32)+(uint64_t)i+0x9e3779b97f4a7c15ULL*stream;
    z=(z^(z>>30))*0xbf58476d1ce4e5b9ULL;
    z=(z^(z>>27))*0x94d049bb133111ebULL;
    return ((z^(z>>31))>>11)*0x1p-52-1;
}

static double spot(dg_copy_spot s,double x,double dy) {
    double u=(x-s.x_mm)/s.sigma_mm, v=dy/s.sigma_mm;
    return s.peak*exp(-.5*(u*u+v*v));
}

// Separable normalised point spread, replicating the edge at the aperture.
static void blur(double *image,double *temp,unsigned w,unsigned h,double sigma) {
    if (sigma==0) return;
    int r=(int)ceil(3*sigma);
    double kernel[25]={1},sum=1;
    for (int k=1;k<=r;k++) {
        double u=k/sigma;
        kernel[k]=exp(-.5*u*u);
        sum+=2*kernel[k];
    }
    for (int k=0;k<=r;k++) kernel[k]/=sum;
    for (unsigned y=0;y<h;y++) {
        const double *row=image+(size_t)y*w;
        for (unsigned x=0;x<w;x++) {
            double v=row[x]*kernel[0];
            for (unsigned k=1;k<=(unsigned)r;k++)
                v+=kernel[k]*(row[x<k ? 0 : x-k]+row[x+k>=w ? w-1 : x+k]);
            temp[(size_t)y*w+x]=v;
        }
    }
    for (unsigned y=0;y<h;y++) {
        double *row=image+(size_t)y*w;
        for (unsigned x=0;x<w;x++) row[x]=temp[(size_t)y*w+x]*kernel[0];
        for (unsigned k=1;k<=(unsigned)r;k++) {
            const double *a=temp+(size_t)(y<k ? 0 : y-k)*w;
            const double *b=temp+(size_t)(y+k>=h ? h-1 : y+k)*w;
            for (unsigned x=0;x<w;x++) row[x]+=kernel[k]*(a[x]+b[x]);
        }
    }
}

static double sample(const double *a,unsigned w,unsigned h,int x,int y,double white) {
    return (unsigned)x<w && (unsigned)y<h ? a[(size_t)y*w+(unsigned)x] : white;
}

static double project(const double *a,unsigned w,unsigned h,double x,double y,double white) {
    if (x<=-1 || x>=w || y<=-1 || y>=h) return white;
    int ix=(int)floor(x),iy=(int)floor(y);
    double u=x-ix,v=y-iy;
    double top=(1-u)*sample(a,w,h,ix,iy,white)+u*sample(a,w,h,ix+1,iy,white);
    double bottom=(1-u)*sample(a,w,h,ix,iy+1,white)+u*sample(a,w,h,ix+1,iy+1,white);
    return (1-v)*top+v*bottom;
}

bool dg_copier_read(const dg_copier *c,unsigned w,unsigned h,const double *sheet,
                    dg_copy_pose p,uint32_t seed,double *exposure) {
    if (!valid(c,w,h,sheet,exposure) || !(p.scale>0 && isfinite(p.scale)) ||
        !isfinite(p.dx_mm) || !isfinite(p.dy_mm)) return false;
    size_t n=(size_t)w*h;
    double *temp=malloc(n*sizeof(*temp));
    if (!temp) return false;
    double d=c->dots_per_mm,cx=(w-1)*.5,cy=(h-1)*.5;
    for (unsigned y=0;y<h;y++) {
        double sy=cy+(y-cy-p.dy_mm*d)/p.scale;
        for (unsigned x=0;x<w;x++) {
            double sx=cx+(x-cx-p.dx_mm*d)/p.scale;
            double light=project(sheet,w,h,sx,sy,c->paper);
            if (c->glass.peak) light*=1-spot(c->glass,x/d,y/d-c->glass.y_mm);
            exposure[(size_t)y*w+x]=light;
        }
    }
    blur(exposure,temp,w,h,c->optics_mm*d);
    free(temp);
    for (size_t i=0;i<n;i++) exposure[i]=clamp(exposure[i]+c->read_noise*noise(seed,i,1));
    return true;
}

static double develop(const dg_copier *c,double charge) {
    if (!c->transition) return charge>=c->threshold ? 1 : 0;
    double t=clamp(.5+(charge-c->threshold)/c->transition);
    return t*t*(3-2*t);
}

bool dg_copier_print(const dg_copier *c,unsigned w,unsigned h,const double *exposure,
                     uint32_t seed,double *sheet) {
    if (!valid(c,w,h,exposure,sheet)) return false;
    size_t n=(size_t)w*h;
    double *temp=malloc(n*sizeof(*temp));
    if (!temp) return false;
    for (unsigned y=0;y<h;y++) {
        double dy=c->drum.peak ? remainder(y/c->dots_per_mm-c->drum.y_mm,c->drum_pitch_mm) : 0;
        for (unsigned x=0;x<w;x++) {
            size_t i=(size_t)y*w+x;
            double coverage=develop(c,1-exposure[i]);
            if (c->drum.peak) coverage+=(1-coverage)*spot(c->drum,x/c->dots_per_mm,dy);
            sheet[i]=coverage*clamp(c->transfer+c->transfer_noise*noise(seed,i,2));
        }
    }
    blur(sheet,temp,w,h,c->fuse_mm*c->dots_per_mm);
    free(temp);
    for (size_t i=0;i<n;i++) {
        double white=clamp(c->paper+c->texture*noise(seed,i,3));
        sheet[i]=clamp(white+(c->toner-white)*sheet[i]);
    }
    return true;
}
