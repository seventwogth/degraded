// One 20 ms flash on an otherwise black, locked raster.
#include "feedback.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

enum { ROWS=DG_PAL_ROWS/2, W=DG_CRT_WIDTH, S=DG_PAL_WIDTH };
static uint8_t rgb[DG_CRT_BYTES];
static dg_pal_line lines[ROWS];
static const double cx=(W-1)*.5, cy=(DG_PAL_ROWS-1)*.5;

static void raster(unsigned field,bool flash) {
    memset(lines,0,sizeof lines);
    for (unsigned i=0;i<ROWS;i++) {
        dg_pal_line *l=lines+i;
        l->number=(field%2 ? 336 : 23)+i;
        l->start=(uint64_t)(field/2)*625*DG_PAL_H+(l->number-1)*DG_PAL_H;
        if (!flash || i<128 || i>=160) continue;
        for (int x=0;x<S;x++)
            if (fabs((x+.5)*W/S-.5-cx-200)<32) memset(l->rgb+3*x,128,3);
    }
}

// Measure the linear drive to the beam, upstream of any residual light.
typedef struct { double x,y,flux,peak; } spot;
static spot measure(void) {
    spot p={0};
    for (int i=0;i<ROWS;i++) for (int j=0;j<S;j++) {
        int code=lines[i].rgb[3*j];
        if (!code) continue;
        double v=pow(code/255.,2.2);
        p.x+=v*((j+.5)*W/S-.5-cx);
        p.y+=v*(dg_pal625_row(lines[i].number-1)-cy);
        p.flux+=v;
        p.peak=fmax(p.peak,v);
    }
    if (p.flux) { p.x/=p.flux; p.y/=p.flux; }
    return p;
}

static void pulse(unsigned delay,unsigned returns) {
    feedback *f=feedback_create(delay,.020,.00001);
    loop_settings s={.input=1,.gain=1,.zoom=.9,.angle=10};
    CHECK(f);
    spot start={0};
    printf("delay,n,x,y,flux,peak,error_px\n");
    for (unsigned field=0;field<=delay*returns;field++) {
        raster(field,!field);
        double light;
        CHECK(feedback_field(f,lines,ROWS,s,rgb,&light));
        spot p=measure();
        if (field%delay) {
            CHECK(!p.flux && light<1e-10);
            continue;
        }
        CHECK(p.flux>0 && light>0);
        if (!field) start=p;
        unsigned n=field/delay;
        double angle=n*3.141592653589793/18;
        double x=pow(.9,n)*(start.x*cos(angle)-start.y*sin(angle));
        double y=pow(.9,n)*(start.x*sin(angle)+start.y*cos(angle));
        double error=hypot(p.x-x,p.y-y);
        printf("%u,%u,%.4f,%.4f,%.7g,%.7g,%.5g\n",delay,n,p.x,p.y,p.flux/start.flux,
               p.peak/start.peak,error);
        CHECK(error<2);
    }
    feedback_destroy(f);
}

static void afterglow(void) {
    feedback *f=feedback_create(2,.040,.004);
    loop_settings s={.input=1,.gain=.8,.zoom=1};
    CHECK(f);
    double light;
    raster(0,true);
    CHECK(feedback_field(f,lines,ROWS,s,rgb,&light));
    raster(1,false);
    CHECK(feedback_field(f,lines,ROWS,s,rgb,&light));
    CHECK(!measure().flux && light>0);
    raster(2,false);
    CHECK(feedback_field(f,lines,ROWS,s,rgb,&light));
    CHECK(measure().flux>0);
    feedback_destroy(f);
}

static double response(double gain,bool flash) {
    feedback *f=feedback_create(2,.040,.001);
    loop_settings s={.input=1,.gain=gain,.zoom=1};
    CHECK(f);
    double light;
    for (unsigned field=0;field<9;field++) {
        raster(field,field<2 && flash);
        CHECK(feedback_field(f,lines,ROWS,s,rgb,&light));
    }
    feedback_destroy(f);
    return measure().peak;
}

int main(void) {
    CHECK(!feedback_create(0,.020,.004) && !feedback_create(26,.020,.004));
    pulse(1,1);
    pulse(2,10);
    afterglow();
    CHECK(response(5,false)==0);
    double low=response(.5,true), high=response(2,true);
    printf("peak at 160 ms: gain 0.5 = %g, gain 2 = %g\n",low,high);
    CHECK(low>0 && low<.04 && high>.8 && high<=1);
    return 0;
}
