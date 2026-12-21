#include "degraded/scan.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static const dg_scan_receiver both={true,true,81};

static void check_gray(void) {
    dg_scan_format f=dg_scan_get_format(DG_SCAN_GRAY);
    CHECK(f.width==160 && f.height==120 && f.samples==1023840);
    size_t bytes=f.width*f.height*3;
    uint8_t *input=malloc(bytes),*output=malloc(bytes);
    size_t shift=1731,n=shift+f.samples;
    double *s=calloc(n,sizeof(*s));
    dg_scan_line lines[120];
    CHECK(input && output && s);
    memset(input,128,bytes);
    CHECK(!dg_scan_decode(DG_SCAN_GRAY,s,n,both,output,lines));
    CHECK(dg_scan_encode(DG_SCAN_GRAY,input,s+shift));
    CHECK(!dg_scan_decode(DG_SCAN_GRAY,s,n-2*8448,both,output,lines));
    CHECK(!dg_scan_decode(DG_SCAN_GRAY,s,n,(dg_scan_receiver){true,true,80},output,NULL));
    CHECK(dg_scan_decode(DG_SCAN_GRAY,s,n,both,output,lines));
    for (unsigned i=0;i<120;i++) {
        CHECK(lines[i].detected && !lines[i].missing);
        CHECK(fabs(lines[i].sync_end-(shift+5280+i*8448))<3);
        CHECK(fabs(lines[i].speed-1)<.0002);
        CHECK(output[3*(160*i+80)]==128);
    }
    // Remove one pulse but keep the image samples, then erase a whole row.
    memset(s+shift+4800+17*8448,0,480*sizeof(*s));
    memset(s+shift+4800+64*8448,0,8448*sizeof(*s));
    CHECK(dg_scan_decode(DG_SCAN_GRAY,s,n,both,output,lines));
    CHECK(!lines[17].detected && !lines[17].missing);
    CHECK(!lines[64].detected && lines[64].missing==160);
    CHECK(lines[65].detected && output[3*(160*65+80)]==128);
    s[0]=NAN;
    CHECK(!dg_scan_decode(DG_SCAN_GRAY,s,n,both,output,NULL));
    free(s);
    free(input);
    free(output);
}

static void check_martin(void) {
    dg_scan_format f=dg_scan_get_format(DG_SCAN_M1);
    CHECK(f.width==320 && f.height==256 && f.samples==5529608);
    uint8_t *rgb=malloc(f.width*f.height*3);
    double *s=malloc(f.samples*sizeof(*s));
    dg_scan_line lines[256];
    CHECK(rgb && s);
    for (unsigned i=0;i<f.width*f.height;i++) {
        rgb[3*i]=230;
        rgb[3*i+1]=24;
        rgb[3*i+2]=117;
    }
    CHECK(dg_scan_encode(DG_SCAN_M1,rgb,s));
    CHECK(dg_scan_decode(DG_SCAN_M1,s,f.samples,both,rgb,lines));
    for (unsigned y=0;y<256;y++) {
        CHECK(lines[y].detected && !lines[y].missing);
        CHECK(fabs(lines[y].sync_end-48*(914.862+y*446.446))<4);
        unsigned i=3*(320*y+160);
        CHECK(abs(rgb[i]-230)<=1 && abs(rgb[i+1]-24)<=1 && abs(rgb[i+2]-117)<=1);
    }
    // Replace the even parity tone (1100) with a valid low tone for 0.
    for (unsigned i=850*48;i<880*48;i++)
        s[i]=.6*sin(6.283185307179586*1300*i/48000);
    CHECK(!dg_scan_decode(DG_SCAN_M1,s,f.samples,both,rgb,NULL));
    free(s);
    free(rgb);
}

int main(void) {
    CHECK(!dg_scan_get_format((dg_scan_mode)77).samples);
    CHECK(!dg_scan_encode(DG_SCAN_GRAY,NULL,NULL));
    check_gray();
    check_martin();
    return 0;
}
