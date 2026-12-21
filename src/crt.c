#include "degraded/display.h"

#include <math.h>
#include <stdlib.h>

enum { W=DG_CRT_WIDTH, H=DG_PAL_ROWS, ACTIVE=252 };
static const double step=(double)DG_PAL_FIELD/DG_PAL_RATE;

struct dg_crt {
    double exposure,decay,retention,gamma[256];
    uint64_t start;
    unsigned slot;
    bool split;
    dg_pal_line partial;
    double dose[3][DG_CRT_BYTES];
};

static void init_gamma(double gamma[256]) {
    for (int i=0;i<256;++i) gamma[i]=pow(i/255.,2.2);
}

dg_crt *dg_crt_create(double exposure,double decay) {
    if (!(exposure>0 && exposure<=2*step && decay>0 && isfinite(decay))) return NULL;
    dg_crt *crt=calloc(1,sizeof(*crt));
    if (!crt) return NULL;
    crt->exposure=exposure;
    crt->decay=decay;
    crt->retention=exp(-step/decay);
    init_gamma(crt->gamma);
    return crt;
}

void dg_crt_destroy(dg_crt *crt) { free(crt); }

// RGB codes describe a flash of linear energy at the beam's arrival time.
// Integrate its dose before combining the 13/8 samples per square pixel.
static void excite(double *dst,const dg_pal_line *line,const double gamma[256],
                   uint64_t first,uint64_t stop,uint64_t end,double exposure,double decay) {
    int y=dg_pal625_row(line->number-1);
    if (y<0 || line->start>=end) return;
    // Place the flash along the deflected beam before phosphor decay.
    // The unused 49 raster rows pass the bezel as a dark band during roll.
    double scale=1+line->expansion;
    double centre=(H-1)*.5;
    double row=centre+remainder((y-centre)*scale+line->v_error,625);
    if (!(row>-1 && row<H && scale>.5 && scale<1.5 && fabs(line->h_error)<DG_PAL_H)) return;
    int top=(int)floor(row);
    double frac=row-top;
    double shift=-8*line->h_error-.5*W*13*line->expansion;
    double age=(end-line->start)/(double)DG_PAL_RATE;
    for (int x=0;x<DG_PAL_WIDTH;++x) {
        uint64_t offset=ACTIVE+x;
        if (offset>=stop-line->start) break;
        if (first>line->start && offset<first-line->start) continue;
        double close=age-offset/(double)DG_PAL_RATE;
        double light=dg_phosphor(close-exposure,close,decay);
        double a=x*8*scale+shift,b=a+8*scale;
        for (int j=(int)fmax(0,floor(a/13));j<W && j*13<b;++j) {
            double w=(fmin(b,(j+1)*13)-fmax(a,j*13))/13;
            for (int c=0;c<3;++c) {
                double dose=light*w*gamma[line->rgb[3*x+c]];
                if (top>=0) dst[3*(top*W+j)+c]+=dose*(1-frac);
                if (frac && top+1<H) dst[3*((top+1)*W+j)+c]+=dose*frac;
            }
        }
    }
}

// Beam footprint with zero extension at the bezel.
static void capture(const double *energy,uint8_t *rgb,float *light) {
    const double spot[]={.15,.70,.15};
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) for (int c=0;c<3;++c) {
        double v=0;
        for (int j=-1;j<=1;++j) for (int i=-1;i<=1;++i)
            if (x+i>=0 && x+i<W && y+j>=0 && y+j<H)
                v+=spot[i+1]*spot[j+1]*energy[3*((y+j)*W+x+i)+c];
        if (light) light[3*(y*W+x)+c]=(float)v;
        rgb[3*(y*W+x)+c]=(uint8_t)round(255*pow(fmin(1,v),1/2.2));
    }
}

bool dg_crt_snapshot(const dg_pal_line *lines,size_t count,uint64_t end,
                     double exposure,double decay,uint8_t rgb[DG_CRT_BYTES]) {
    if ((!lines && count) || !rgb || !(exposure>0 && exposure<=2*step &&
        decay>0 && isfinite(decay))) return false;
    double *energy=calloc(DG_CRT_BYTES,sizeof(double));
    if (!energy) return false;
    double gamma[256];
    init_gamma(gamma);
    for (size_t i=0;i<count;++i) excite(energy,lines+i,gamma,0,end,end,exposure,decay);
    capture(energy,rgb,NULL);
    free(energy);
    return true;
}

// A flash can fall inside the current integration window and the next.
// By the third window it always precedes opening, so all further doses
// follow the same exponential recurrence, even for overlapping windows.
static void schedule(dg_crt *crt,const dg_pal_line *line,uint64_t end) {
    for (int i=0;i<3;++i)
        excite(crt->dose[(crt->slot+i)%3],line,crt->gamma,crt->start,end,
               end+i*DG_PAL_FIELD,crt->exposure,crt->decay);
}

bool dg_crt_field(dg_crt *crt,const dg_pal_line *lines,size_t count,
                  uint8_t rgb[DG_CRT_BYTES]) {
    return dg_crt_field_light(crt,lines,count,rgb,NULL);
}

bool dg_crt_field_light(dg_crt *crt,const dg_pal_line *lines,size_t count,
                        uint8_t rgb[DG_CRT_BYTES],float light[DG_CRT_BYTES]) {
    if (!crt || (!lines && count) || !rgb || crt->start>UINT64_MAX-3*DG_PAL_FIELD)
        return false;
    uint64_t end=crt->start+DG_PAL_FIELD;
    for (size_t i=0;i<count;++i) {
        if (lines[i].start<crt->start || lines[i].start>=end ||
            (i && lines[i].start<lines[i-1].start+DG_PAL_WIDTH+ACTIVE)) return false;
    }
    if (crt->split) schedule(crt,&crt->partial,end);
    crt->split=false;
    for (size_t i=0;i<count;++i) {
        schedule(crt,lines+i,end);
        if (end-lines[i].start<ACTIVE+DG_PAL_WIDTH) {
            crt->partial=lines[i];
            crt->split=true;
        }
    }
    double *current=crt->dose[crt->slot];
    capture(current,rgb,light);
    const double *tail=crt->dose[(crt->slot+2)%3];
    for (int i=0;i<DG_CRT_BYTES;++i) current[i]=tail[i]*crt->retention;
    crt->slot=(crt->slot+1)%3;
    crt->start=end;
    return true;
}
