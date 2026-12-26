// Two independent demonstrations: a chrome lettering reveal and the position
// of a title key relative to the PAL-01 encoder and receiver.
#include "degraded/pal.h"
#include "degraded/signal.h"

#include <math.h>
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <stdlib.h>
#include <string.h>

enum { W=DG_PAL_WIDTH, H=160, N=DG_PAL_H, RGB=DG_PAL_RGB, PROBE=80 };
typedef struct { double x, y; } point;
typedef struct { double r, g, b; } color;
typedef struct { point a, b; double start, length; } segment;
static segment strokes[32];
static size_t count;
static double length;

static void path(int origin, const point *points, int n) {
    point a = {0};
    for (int i=0; i<n; ++i) {
        double y=points[i].y;
        point b={origin+points[i].x-0.23*(y-80),y};
        if (i) {
            double d=hypot(b.x-a.x,b.y-a.y);
            if (count>=sizeof strokes/sizeof strokes[0] || d==0) abort();
            strokes[count++]=(segment){a,b,length,d};
            length+=d;
        }
        a=b;
    }
}

static void lettering(void) {
    // E C H O. Coordinates are in preview pixels.
    path(58,(point[]){{103,32},{0,32},{0,128},{103,128}},4);
    path(58,(point[]){{0,80},{78,80}},2);
    path(192,(point[]){{100,32},{26,32},{0,53},{0,107},{23,128},{100,128}},6);
    path(329,(point[]){{0,128},{0,32}},2);
    path(329,(point[]){{0,80},{96,80}},2);
    path(329,(point[]){{96,32},{96,128}},2);
    path(464,(point[]){{27,32},{75,32},{100,53},{100,107},{73,128},
                       {24,128},{0,107},{0,53},{27,32}},9);
}

static double sat(double a) { return fmin(1,fmax(0,a)); }
static double sq(double a) { return a*a; }
static double glow(double d) { return 1/(1+d*d); }

// Orthographic projection of round strokes. The z component of the normal
// follows from the projected distance to the closest point on the stroke.
static double metal(double x,double y,double time,int light,color *ink) {
    double progress=sat((time-0.20)/1.85);
    double extent=light ? length : progress*length;
    double best=1e6, dx=0, dy=0, along=0;
    for (size_t i=0; i<count; ++i) {
        const segment *s=&strokes[i];
        if (extent<=s->start) break;
        double px=x-s->a.x, py=y-s->a.y;
        double vx=(s->b.x-s->a.x)/s->length, vy=(s->b.y-s->a.y)/s->length;
        double d=fmax(0,fmin(fmin(extent-s->start,s->length),px*vx+py*vy));
        double u=px-vx*d, v=py-vy*d;
        if (u*u+v*v<best) {
            best=u*u+v*v; dx=u; dy=v;
            along=s->start+d;
        }
    }
    double r=10+1.25*sin(.06*x+.09*y+time*3);
    if (!light) {
        // The fine leading stroke fills out independently of its travel.
        double age=time-0.20-1.85*along/length;
        r*=.10+.90*sat(age/.14);
    }
    double cover=sat(r+0.5-sqrt(best));
    if (cover==0) return 0;
    double nx=dx/r+.08*sin(.07*y+time*3);
    double ny=dy/r+.12*cos(.055*x-time*4);
    double nz=sqrt(fmax(0,1-best/(r*r)));
    double k=1/sqrt(nx*nx+ny*ny+nz*nz);
    nx*=k; ny*=k; nz*=k;
    // Reflection of the viewing ray (0,0,-1) in a procedural studio.
    double rx=2*nx*nz, ry=2*ny*nz, rz=2*nz*nz-1;
    double horizon=ry+.32*rx+.18*sin(3*rz+time*2.5);
    double soft=glow(2.8*(horizon+.4)), rim=glow(16*(horizon+.14));
    double strip=glow(22*(horizon-.38)), edge=glow(20*(rx+.55*rz-.3));
    double dist=x-(progress*760-70)+24*rx;
    double key=light ? .018+.982*sat(.5-dist/100)+1.8*glow(dist/14) : 1;
    double v=.045+.46*soft+.75*rim+.58*strip+.8*edge+.3*sq(1-nz);
    *ink=(color){sat(key*(v+.2*strip)),sat(key*(v+.10*soft)),
                 sat(key*(v+.29*soft+.08))};
    return cover;
}

static color background(double x,double y) {
    double a=glow((x-458)/152)*glow((y-62)/80);
    double b=glow((x-103)/127)*glow((y-130)/59);
    double c=glow((y-88+.075*x)/1.4)+.58*glow((x-365-.37*y)/1.1);
    return (color){.022+.13*a+.072*c, .035+.074*a+.13*b+.21*c,
                   .075+.21*a+.19*b+.25*c};
}

static double mix(double a,double b,double m) { return a+(b-a)*m; }
static uint8_t byte(double a) { return (uint8_t)lround(255*sat(a)); }

static int animate(void) {
    for (int frame=0; frame<75; ++frame)
        for (int mode=0; mode<2; ++mode)
            for (int y=0; y<H; ++y) {
                uint8_t row[RGB/2];
                for (int x=0; x<W/2; ++x) {
                    color a=background(x,y), b={0};
                    double m=frame<70 ? metal(x,y,frame/25.0,mode,&b) : 0;
                    row[x*3]=byte(mix(a.r,b.r,m));
                    row[x*3+1]=byte(mix(a.g,b.g,m));
                    row[x*3+2]=byte(mix(a.b,b.b,m));
                }
                if (fwrite(row,1,sizeof row,stdout)!=sizeof row) return 1;
            }
    return 0;
}

typedef struct { uint8_t rows[H][RGB]; int n; } raster;
static raster images[2];

static bool capture(void *ctx,const dg_pal_line *line) {
    raster *out=ctx;
    if (out->n>=H || line->start!=(uint64_t)out->n*N ||
        (line->state==DG_PAL_COLOR)!=(out->n>0)) return false;
    memcpy(out->rows[out->n++],line->rgb,RGB);
    return true;
}

// Run the same source twice, with and without a title in front of the encoder.
// In the second pass, key the original strokes over the received background.
static int compare(void) {
    int status=1;
    dg_pal_encoder *tx=dg_pal_encoder_create();
    dg_pal_receiver *rx=dg_pal_receiver_create(5);
    dg_graph *g=dg_graph_create(DG_PAL_RATE);
    if (!tx || !rx || !g) goto done;
    double signal[N], sync[N], reference[N];
    dg_probe p={dg_lowpass_rc(g,DG_INPUT,620,510e-12),sync};
    for (int pass=0; pass<2; ++pass) {
        dg_graph_reset(g);
        dg_pal_receiver_reset(rx);
        for (int y=0; y<H; ++y) {
            double row[RGB],key[W],title[RGB];
            for (int i=0; i<W; ++i) {
                double x=i*.5;
                color a=background(x,y),b={0};
                key[i]=metal(x,y,2.40,0,&b);
                title[3*i]=b.r; title[3*i+1]=b.g; title[3*i+2]=b.b;
                row[3*i]=a.r; row[3*i+1]=a.g; row[3*i+2]=a.b;
            }
            if (!pass)
                for (int i=0; i<RGB; ++i) row[i]=mix(row[i],title[i],key[i/3]);
            dg_pal_encode(tx,y,true,row,signal);
            if (!dg_render(g,signal,N,&p,1) ||
                !dg_pal_decode(rx,signal,sync,N,capture,&images[pass]) ||
                images[pass].n!=y+1) goto done;
            if (pass) {
                uint8_t *pixels=images[pass].rows[y];
                for (int i=0; i<RGB; ++i)
                    pixels[i]=byte(mix(pixels[i]/255.0,title[i],key[i/3]));
            }
            if (y==PROBE && !pass) memcpy(reference,signal,sizeof signal);
            if (y==PROBE && pass) {
                fprintf(stderr,"sample,time_us,early_V,late_V,delta_V\n");
                for (int i=0; i<N; ++i)
                    fprintf(stderr,"%d,%.9f,%.10g,%.10g,%.10g\n",i,i/24.0,
                            reference[i],signal[i],reference[i]-signal[i]);
            }
        }
        if (fwrite(images[pass].rows,RGB,H,stdout)!=H) goto done;
    }
    status=ferror(stderr);
done:
    dg_graph_destroy(g);
    dg_pal_receiver_destroy(rx);
    dg_pal_encoder_destroy(tx);
    return status;
}

int main(int argc,char **argv) {
#ifdef _WIN32
    if (_setmode(_fileno(stdout),_O_BINARY)==-1) return 1;
#endif
    lettering();
    if (argc==1) return animate();
    if (argc==2 && !strcmp(argv[1],"--pal")) return compare();
    fputs("Usage: title [--pal]\n",stderr);
    return 2;
}
