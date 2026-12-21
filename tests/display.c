#include "degraded/display.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

static void afterglow(double exposure,double decay) {
    static uint8_t movie[DG_CRT_BYTES],snapshot[DG_CRT_BYTES];
    const unsigned f=DG_PAL_FIELD;
    // One line crosses a 20 ms boundary, as in a cropped recording.
    dg_pal_line lines[]={{.start=100,.number=130},{.start=f-800,.number=171},
                         {.start=f+5000,.number=451},{.start=4*f+127,.number=130}};
    for (int i=0;i<4;++i) memset(lines[i].rgb,255-30*i,sizeof(lines[i].rgb));
    dg_crt *crt=dg_crt_create(exposure,decay);
    CHECK(crt && !dg_crt_field(crt,lines,4,movie));
    size_t pos=0;
    for (unsigned n=1;n<=8;++n) {
        size_t first=pos;
        while (pos<4 && lines[pos].start<n*f) ++pos;
        CHECK(dg_crt_field(crt,pos==first ? NULL : lines+first,pos-first,movie));
        CHECK(dg_crt_snapshot(lines,4,n*f,exposure,decay,snapshot));
        CHECK(!memcmp(movie,snapshot,DG_CRT_BYTES));
        if (n==4 && decay>.02)
            CHECK(movie[3*(dg_pal625_row(129)*DG_CRT_WIDTH+384)]>0);
    }
    dg_crt_destroy(crt);
}

int main(void) {
    CHECK(!dg_crt_create(.041,.001) && !dg_crt_create(.04,NAN));
    afterglow(.04,.001);
    afterglow(.027,.09);
    afterglow(.006,.05);
    // Half the flash remains at tau*ln(2). Adjacent exposures add.
    double tau=.001,t=tau*log(2);
    CHECK(dg_phosphor(-2,-1,tau)==0);
    CHECK(fabs(dg_phosphor(-1,t,tau)-.5)<1e-14);
    CHECK(fabs(dg_phosphor(t,2*t,tau)-.25)<1e-14);
    CHECK(fabs(dg_phosphor(-1,t,tau)+dg_phosphor(t,1,tau)-1)<1e-14);
    CHECK(fabs(dg_phosphor(0,1e-16,tau)-1e-13)<1e-25);

    enum { W=256,H=128 };
    static double gradient[H*W];
    static uint8_t out[H*W];
    for (unsigned i=0;i<W*H;++i) gradient[i]=(i%W)/255.;
    CHECK(!dg_quantize(gradient,out,SIZE_MAX,H,2,DG_BAYER));
    CHECK(!dg_quantize(gradient,out,1,0,2,DG_BAYER));
    CHECK(!dg_quantize(gradient,out,1,1,1,DG_QUANTIZE));
    CHECK(dg_quantize(gradient,out,1,1,2,DG_FLOYD_STEINBERG) && !out[0]);
    for (int m=0;m<3;++m) {
        CHECK(dg_quantize(gradient,out,W,H,m==0 ? 4 : 2,(dg_method)m));
        double sum=0;
        for (unsigned i=0;i<H*W;++i) {
            CHECK(out[i]%(m==0 ? 85 : 255)==0);
            sum+=out[i]/255.;
        }
        printf("gradient %d: %.7f\n",m,sum/(H*W));
        CHECK(fabs(sum/(H*W)-.5)<.003);
    }
    for (int i=0;i<16;i++) gradient[i]=.5;
    CHECK(dg_quantize(gradient,out,4,4,2,DG_BAYER));
    for (int i=0;i<16;i++) CHECK(out[i]==(((i%4+i/4)%2) ? 0 : 255));
    double tile[128]={0};
    const char strokes[]=" /\\-|";
    for (int i=0;strokes[i];++i) {
        for (int j=0;j<128;++j) {
            int x=j%8,y=j/16;
            tile[j]=(i==1 && x+y==7) || (i==2 && x==y) ||
                    (i==3 && (y==3 || y==4)) || (i==4 && (x==3 || x==4));
        }
        uint8_t mask[8];
        CHECK(dg_ascii(tile,8,mask)==strokes[i]);
        for (int j=0;j<128;j++) CHECK(((mask[j/16]>>(7-j%8))&1)==tile[j]);
    }
    return 0;
}
