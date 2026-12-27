#include "lens.h"
#include "sampling.h"

#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

// Dimensions in mm. This is an illustrative wide-angle lens, not a
// calibration of a particular camera. The scene fills a 4:3 window at
// nominal focus; pixels beyond that window still illuminate the lens.
static const double focal=4.1,object=3000,sensor_w=3.6,sensor_h=2.7;
enum { VEIL_W=64, VEIL_H=48 };

typedef struct {
    size_t first,count;
    double *weights;
} footprint;

typedef struct {
    footprint *x,*y;
    int cols,rows;
} projection;

// Premultiplied linear RGB and aperture coverage. Row differences let a
// source pixel illuminate a disc in O(radius) instead of O(area).
typedef struct { double v[4]; } span;

struct lens {
    projection core[3],veil;
    sample_point *x,*y;
    unsigned width,height,input_w,input_h;
    bool linear,sensor_only;
    double lut[256],transmission[CCD_ROWS][CCD_COLS];
    double *source,*horizontal;
    double scattered[VEIL_H][VEIL_W];
    double near_inv,far_inv,aperture;
    span *layer,*composite;
};

// Primitive of the normal CDF. Differences integrate the PSF over the
// finite photosite as well as the full area of every source pixel.
static double primitive(double x,double sigma) {
    if (!sigma) return fmax(0,x); // Ideal aperture, no optical blur.
    double u=x/sigma;
    return .5*x*erfc(-u*.7071067811865475)+.3989422804014327*sigma*exp(-.5*u*u);
}

static double edge(double x,double pitch,double sigma) {
    return (primitive(x,sigma)-primitive(x-pitch,sigma))/pitch;
}

static void free_axis(footprint *axis,int n) {
    if (axis) for (int i=0;i<n;++i) free(axis[i].weights);
    free(axis);
}

static footprint *make_axis(int n,unsigned input,double extent,double pitch_in,double sigma) {
    footprint *axis=calloc(n,sizeof(*axis));
    if (!axis) return NULL;
    double pitch=extent/n;
    for (int i=0;i<n;++i) {
        // All geometry stays in the image plane. Outside the finite
        // luminous rectangle there is no incident light.
        double left=(i-.5*n)*pitch+.5*input*pitch_in;
        double lo=fmax(0,floor((left-5*sigma)/pitch_in));
        double hi=fmin(input,ceil((left+pitch+5*sigma)/pitch_in));
        if (hi<=lo) continue;
        footprint *f=axis+i;
        f->first=(size_t)lo;
        f->count=(size_t)(hi-lo);
        f->weights=calloc(f->count,sizeof(double));
        if (!f->weights) { free_axis(axis,n); return NULL; }
        double prev=edge(lo*pitch_in-left,pitch,sigma);
        for (size_t j=0;j<f->count;++j) {
            double next=edge((lo+j+1)*pitch_in-left,pitch,sigma);
            f->weights[j]=fmax(0,next-prev);
            prev=next;
        }
    }
    return axis;
}

static bool prepare(projection *p,const lens *l,int w,int h,double dx,double dy,double sigma) {
    p->cols=w;
    p->rows=h;
    p->x=make_axis(w,l->width,sensor_w,dx,sigma);
    p->y=make_axis(h,l->height,sensor_h,dy,sigma);
    return p->x && p->y;
}

// Extend the same grid symmetrically for off-frame lights. Even at the
// closest focus, the lens kernels reach less than one crop beyond the frame.
static sample_point *sample_axis(unsigned input,double crop,int n,unsigned *size) {
    int margin=(int)fmin(n,ceil(.5*(input-crop)*n/crop));
    *size=n+2*margin;
    sample_point *axis=malloc(*size*sizeof(*axis));
    if (!axis) return NULL;
    for (int i=0;i<n+2*margin;++i) axis[i]=sample_at(input,crop,i-margin,n);
    return axis;
}

void lens_destroy(lens *l) {
    if (!l) return;
    projection *planes[]={l->core,l->core+1,l->core+2,&l->veil};
    for (size_t i=0;i<sizeof planes/sizeof *planes;++i) {
        projection *p=planes[i];
        free_axis(p->x,p->cols);
        free_axis(p->y,p->rows);
    }
    free(l->x);
    free(l->y);
    free(l->source);
    free(l->horizontal);
    free(l->layer);
    free(l->composite);
    free(l);
}

lens *lens_create(unsigned width,unsigned height,const camera_settings *s) {
    size_t widest=width>CCD_COLS ? width : CCD_COLS;
    if (!width || !height || width>INT_MAX || height>INT_MAX || s->source_height>DG_PAL_ROWS ||
        height>SIZE_MAX/sizeof(double)/widest) return NULL;
    lens *l=calloc(1,sizeof(*l));
    if (!l) return NULL;
    l->input_w=l->width=width;
    l->input_h=l->height=height;
    l->linear=s->linear;
    double dx=fmax(sensor_w/width,sensor_h/height),dy=dx;
    if (s->source_height) {
        l->x=sample_axis(width,fmin(width,height*4./3),DG_PAL_WIDTH,&l->width);
        l->y=sample_axis(height,fmin(height,width*.75),s->source_height,&l->height);
        if (!l->x || !l->y) goto fail;
        dx=sensor_w/DG_PAL_WIDTH;
        dy=sensor_h/s->source_height;
    }
    l->source=malloc((size_t)l->height*l->width*sizeof(double));
    size_t work=(size_t)l->height*CCD_COLS;
    if (l->x && (size_t)width*height>work) work=(size_t)width*height;
    l->horizontal=malloc(work*sizeof(double));
    if (!l->source || !l->horizontal) goto fail;
    for (int i=0;i<256;++i) l->lut[i]=pow(i/255.,2.2);

    if (s->sensor_only) {
        // Keep the finite photosite area. Bypass the lens PSF, scatter,
        // magnification and falloff, including at the edges of the frame.
        l->sensor_only=true;
        for (int c=0;c<3;++c)
            if (!prepare(l->core+c,l,CCD_COLS,CCD_ROWS,dx,dy,0)) goto fail;
        return l;
    }
    double focus=1000*s->focus_m, n=s->f_number;
    if (s->depth) {
        if (s->projected || s->source_height || !(s->depth_near_m>=.1 &&
            s->depth_far_m>s->depth_near_m && s->depth_far_m<=10000 && n>=1)) goto fail;
        l->near_inv=.001/s->depth_near_m;
        l->far_inv=.001/s->depth_far_m;
        l->aperture=focal/n;
        size_t count=(size_t)width*height;
        if (count>SIZE_MAX/sizeof(span)) goto fail;
        l->layer=malloc(count*sizeof(span));
        l->composite=malloc(count*sizeof(span));
        if (!l->layer || !l->composite) goto fail;
        // Keep framing and transmission fixed at the reference setting.
        // Spatially varying defocus replaces the planar emitter's blur.
        focus=object;
    }
    // For an externally projected image the renderer has already traced
    // rays through the entrance pupil. Preserve its framing and visibility.
    double v=s->projected ? focal : 1/(1/focal-1/focus);
    double v0=s->projected ? focal : 1/(1/focal-1/object);
    dx=dx*v/v0;
    dy=dy*v/v0;
    double diameter=focal/n*fabs(1-v/v0);
    const double lambda[]={.00062,.00054,.00046}, magnification[]={1.0012,1,.9988};
    for (int c=0;c<3;++c) {
        // Match the per-axis variance of the defocus disc, approximate
        // the diffraction core by its FWHM, add residual lens blur.
        double sigma=hypot(diameter/4,hypot(.44*lambda[c]*n,.0032*2/n));
        double m=magnification[c];
        if (!prepare(l->core+c,l,CCD_COLS,CCD_ROWS,dx*m,dy*m,sigma)) goto fail;
    }
    // A broad second optical path carries 6% of the flux. Its 65 um
    // Gaussian varies slowly enough to sample on a coarser grid.
    if (!prepare(&l->veil,l,VEIL_W,VEIL_H,dx,dy,hypot(.065,diameter/4))) goto fail;
    double relative=2*focal/(n*v);
    for (int y=0;y<CCD_ROWS;++y) for (int x=0;x<CCD_COLS;++x) {
        double u=((x+.5)/CCD_COLS-.5)*sensor_w/v;
        double w=((y+.5)/CCD_ROWS-.5)*sensor_h/v;
        double cos2=1/(1+u*u+w*w);
        l->transmission[y][x]=relative*relative*cos2*cos2;
    }
    return l;
fail:
    lens_destroy(l);
    return NULL;
}

static void horizontal(lens *l,const projection *p) {
    for (size_t y=0;y<l->height;++y) {
        const double *row=l->source+y*l->width;
        for (int x=0;x<p->cols;++x) {
            const footprint *f=p->x+x;
            double sum=0;
            for (size_t i=0;i<f->count;++i) sum+=f->weights[i]*row[f->first+i];
            l->horizontal[y*p->cols+x]=sum;
        }
    }
}

static void vertical(const lens *l,const projection *p,int y,double *line) {
    const footprint *f=p->y+y;
    for (int x=0;x<p->cols;++x) line[x]=0;
    for (size_t i=0;i<f->count;++i) {
        const double *row=l->horizontal+(f->first+i)*p->cols;
        for (int x=0;x<p->cols;++x) line[x]+=f->weights[i]*row[x];
    }
}

static double sample_veil(const lens *l,int x,int y) {
    double u=fmin(VEIL_W-1,fmax(0,(x+.5)*VEIL_W/CCD_COLS-.5));
    double v=fmin(VEIL_H-1,fmax(0,(y+.5)*VEIL_H/CCD_ROWS-.5));
    int i=(int)u,j=(int)v;
    int k=i+1<VEIL_W ? i+1 : i, m=j+1<VEIL_H ? j+1 : j;
    double a=l->scattered[j][i]*(1-(u-i))+l->scattered[j][k]*(u-i);
    double b=l->scattered[m][i]*(1-(u-i))+l->scattered[m][k]*(u-i);
    return a*(1-(v-j))+b*(v-j);
}

static double read_light(const lens *l,const uint8_t *pixels,size_t i) {
    if (!l->linear) return l->lut[pixels[i]];
    const uint8_t *b=pixels+4*i;
    uint32_t bits=b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24;
    float v;
    memcpy(&v,&bits,sizeof(v));
    return v;
}

static bool project(lens *l,const uint8_t *pixels,sensor_plane light) {
    for (int c=0;c<3;++c) {
        // Reuse the projection scratch plane until the source grid is ready.
        double *input=l->x ? l->horizontal : l->source;
        for (size_t i=0;i<(size_t)l->input_w*l->input_h;++i) {
            if (l->composite) input[i]=l->composite[i].v[c];
            else if (l->x && !l->linear) input[i]=pixels[3*i+c];
            else {
                double value=read_light(l,pixels,3*i+c);
                if (!isfinite(value) || value<0) return false;
                input[i]=value;
            }
        }
        // Match image_row in RGB code values. Linear sources keep their
        // original units, including highlights above reference white.
        if (l->x) for (size_t j=0;j<l->height;++j) {
            sample_point y=l->y[j];
            const double *a=input+y.a*l->input_w,*b=input+y.b*l->input_w;
            for (size_t i=0;i<l->width;++i) {
                sample_point x=l->x[i];
                double v=interpolate(x,y,a[x.a],a[x.b],b[x.a],b[x.b]);
                l->source[j*l->width+i]=l->linear ? v : pow(v/255,2.2);
            }
        }
        if (!l->sensor_only) {
            horizontal(l,&l->veil);
            for (int y=0;y<VEIL_H;++y) vertical(l,&l->veil,y,l->scattered[y]);
        }
        horizontal(l,l->core+c);
        for (int y=0;y<CCD_ROWS;++y) {
            double row[CCD_COLS];
            vertical(l,l->core+c,y,row);
            for (int x=0;x<CCD_COLS;++x) {
                if (l->sensor_only) { light[y][x][c]=row[x]; continue; }
                double irradiance=.94*row[x]+.06*sample_veil(l,x,y);
                light[y][x][c]=irradiance*l->transmission[y][x];
            }
        }
    }
    return true;
}

bool lens_project(lens *l,const uint8_t *pixels,sensor_plane light) {
    return !l->composite && project(l,pixels,light);
}

// Each horizontal chord has constant weight. Blend adjacent discrete
// radii to avoid popping when the focus crosses a pixel boundary.
enum { MAX_RADIUS=64 };
typedef struct { int half[MAX_RADIUS+1]; double area; } disc;

static void spread(lens *l,const disc *d,int r,int x,int y,const span *source,double fraction) {
    int w=(int)l->width,h=(int)l->height;
    span energy;
    for (int c=0;c<4;c++) energy.v[c]=source->v[c]*(fraction/d->area);
    for (int j=-r;j<=r;j++) {
        if (j < -y || j>=h-y) continue;
        int dx=d->half[abs(j)];
        span *row=l->layer+(size_t)(y+j)*w;
        span *left=row+(x>dx ? x-dx : 0);
        for (int c=0;c<4;c++) left->v[c]+=energy.v[c];
        if (dx<w-x-1) {
            span *right=row+x+dx+1;
            for (int c=0;c<4;c++) right->v[c]-=energy.v[c];
        }
    }
}

bool lens_project_depth(lens *l,const uint8_t *pixels,const uint8_t *depth,
                        double focus_m,sensor_plane light) {
    if (!l->composite || !depth || !(focus_m>=.1 && focus_m<=10000)) return false;
    double inv=.001/focus_m, v=1/(1/focal-inv);
    double pitch=fmax(sensor_w/l->width,sensor_h/l->height);
    double scale=.5*l->aperture*v/pitch;
    int limit=(int)ceil(fmin(MAX_RADIUS,scale*fmax(fabs(l->near_inv-inv),fabs(l->far_inv-inv))));
    disc kernel[MAX_RADIUS+1];
    for (int r=0;r<=limit;r++) {
        kernel[r].area=0;
        for (int j=0;j<=r;j++) {
            int dx=(int)sqrt(r*r-j*j);
            kernel[r].half[j]=dx;
            kernel[r].area+=(2*dx+1)*(j ? 2 : 1);
        }
    }
    size_t count=(size_t)l->width*l->height;
    memset(l->composite,0,count*sizeof(span));
    // Composite four inverse-depth intervals from far to near. A sharp
    // foreground covers defocused background light, including at silhouettes.
    for (int band=0;band<4;band++) {
        memset(l->layer,0,count*sizeof(span));
        for (unsigned y=0;y<l->height;y++) for (unsigned x=0;x<l->width;x++) {
            size_t i=(size_t)y*l->width+x;
            int z=depth[2*i]+256*depth[2*i+1];
            if (z/16384!=band) continue;
            double diopter=l->far_inv+(l->near_inv-l->far_inv)*(z/65535.);
            double radius=fmin(limit,scale*fabs(diopter-inv));
            int r=(int)radius;
            span energy={{0,0,0,1}};
            for (int c=0;c<3;c++) {
                double value=read_light(l,pixels,3*i+c);
                if (!isfinite(value) || value<0) return false;
                energy.v[c]=value;
            }
            spread(l,kernel+r,r,x,y,&energy,1-(radius-r));
            if (radius>r) spread(l,kernel+r+1,r+1,x,y,&energy,radius-r);
        }
        for (unsigned y=0;y<l->height;y++) {
            span sum={{0}};
            for (unsigned x=0;x<l->width;x++) {
                size_t i=(size_t)y*l->width+x;
                for (int c=0;c<4;c++) sum.v[c]+=l->layer[i].v[c];
                if (sum.v[3]<=1e-12) continue;
                span *out=l->composite+i;
                double alpha=fmin(1,sum.v[3]), norm=alpha/sum.v[3];
                for (int c=0;c<4;c++) out->v[c]=sum.v[c]*norm+(1-alpha)*out->v[c];
            }
        }
    }
    // Only the visible surface is available. Renormalize incomplete coverage
    // instead of inserting black at occlusions or along the image border.
    for (size_t i=0;i<count;i++) {
        span *p=l->composite+i;
        if (!(p->v[3]>0)) return false;
        for (int c=0;c<3;c++) p->v[c]=fmax(0,p->v[c]/p->v[3]);
    }
    return project(l,pixels,light);
}
