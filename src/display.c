#include "degraded/display.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

double dg_phosphor(double open,double close,double tau) {
    if (close<=0 || open>=close || tau<=0) return 0;
    double t=fmax(0,open);
    return exp(-t/tau)*(-expm1(-(close-t)/tau));
}

bool dg_quantize(const double *input,uint8_t *out,size_t width,size_t height,
                 unsigned levels,dg_method method) {
    static const int bayer[4][4]={{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
    if (!input || !out || !width || !height || levels<2 || levels>256 ||
        width>SIZE_MAX/sizeof(double)/height || width>SIZE_MAX/sizeof(double)/2-2 ||
        (method!=DG_QUANTIZE && method!=DG_BAYER && method!=DG_FLOYD_STEINBERG))
        return false;
    double *errors=NULL;
    if (method==DG_FLOYD_STEINBERG) {
        errors=calloc(2*(width+2),sizeof(double));
        if (!errors) return false;
    }
    double scale=levels-1;
    for (size_t y=0;y<height;++y) {
        double *row=NULL,*next=NULL;
        if (errors) {
            row=errors+(y%2)*(width+2);
            next=errors+((y+1)%2)*(width+2);
            memset(next,0,(width+2)*sizeof(double));
        }
        for (size_t x=0;x<width;++x) {
            double value=input[y*width+x]*scale;
            double threshold=method==DG_BAYER ? (bayer[y%4][x%4]+.5)/16 : .5;
            if (row) value+=row[x+1];
            double code=fmin(scale,fmax(0,floor(value+1-threshold)));
            out[y*width+x]=(uint8_t)round(code*255/scale);
            if (row) {
                // Discard contributions falling into either guard cell.
                double e=(value-code)/16;
                row[x+2]+=7*e;
                next[x]+=3*e;
                next[x+1]+=5*e;
                next[x+2]+=e;
            }
        }
    }
    free(errors);
    return true;
}

typedef struct { char ch; uint8_t bits[8]; } glyph;
static const glyph atlas[]={
    {' ',{0}}, {'.',{0,0,0,0,0,0,24,24}}, {':',{0,24,24,0,0,24,24,0}},
    {'-',{0,0,0,255,255,0,0,0}}, {'_',{0,0,0,0,0,0,255,255}},
    {'|',{24,24,24,24,24,24,24,24}}, {'/',{1,2,4,8,16,32,64,128}},
    {'\\',{128,64,32,16,8,4,2,1}}, {'+',{24,24,24,255,255,24,24,24}},
    {'=',{0,255,255,0,0,255,255,0}}, {'X',{129,66,36,24,24,36,66,129}},
    {'O',{60,102,195,195,195,195,102,60}}, {'I',{126,24,24,24,24,24,24,126}},
    {'*',{0,90,60,255,255,60,90,0}}, {'#',{102,102,255,102,102,255,102,102}},
    {'M',{195,231,255,219,195,195,195,195}}, {'@',{126,255,195,223,219,223,192,126}},
    {'B',{254,231,231,254,231,231,231,254}}
};

char dg_ascii(const double *tile,size_t stride,uint8_t mask[8]) {
    double mean=0, pixels[64];
    for (int y=0;y<8;++y) for (int x=0;x<8;++x) {
        double v=(tile[2*y*stride+x]+tile[(2*y+1)*stride+x])/2;
        pixels[8*y+x]=v;
        mean+=v/64;
    }
    const glyph *best=atlas;
    double least=1e9;
    for (size_t i=0;i<sizeof atlas/sizeof atlas[0];++i) {
        double error=0,coverage=0;
        for (int j=0;j<64;++j) {
            int ink=(atlas[i].bits[j/8]>>(7-j%8))&1;
            double d=pixels[j]-ink;
            error+=d*d/64;
            coverage+=ink/64.;
        }
        error+=6*(coverage-mean)*(coverage-mean);
        // Prefer a neutral texture when pixel noise barely breaks a tie.
        if (atlas[i].ch=='/' || atlas[i].ch=='\\') error+=.01;
        if (error<least) { best=atlas+i; least=error; }
    }
    if (mask) memcpy(mask,best->bits,8);
    return best->ch;
}
