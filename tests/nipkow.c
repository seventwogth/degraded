#include "degraded/nipkow.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

enum { WINDOW=7680, PIXELS=DG_NIPKOW_PIXELS };
static double image[PIXELS],a[PIXELS],b[PIXELS],wave[WINDOW],chunked[WINDOW];

static void geometry(void) {
    dg_nipkow_config c={750,0,.62,0};
    dg_nipkow *d=dg_nipkow_create(c,NULL);
    CHECK(d);
    dg_nipkow_spot p=dg_nipkow_next(d);
    CHECK(p.hole==0 && p.y_mm>44.8);
    CHECK(dg_nipkow_receive(d,wave,127,a));
    p=dg_nipkow_next(d);
    CHECK(p.y_mm>22.4 && fabs(p.x_mm-21.85)<.0001);
    CHECK(dg_nipkow_receive(d,wave,128,a));
    p=dg_nipkow_next(d);
    CHECK(p.y_mm<0 && p.x_mm<21);
    CHECK(dg_nipkow_receive(d,wave,128,a));
    CHECK(dg_nipkow_next(d).hole==1 && fabs(dg_nipkow_next(d).x_mm-21.15)<.0001);
    CHECK(dg_nipkow_receive(d,wave,WINDOW-383,a));
    CHECK(dg_nipkow_phase(d)==30 && dg_nipkow_next(d).hole==0);
    dg_nipkow_destroy(d);
    for (int delta=-1;delta<=1;delta++) {
        c.rpm=750+delta;
        c.phase=-.25;
        d=dg_nipkow_create(c,NULL);
        CHECK(d && dg_nipkow_next(d).hole==29);
        for (int j=0;j<25;j++) CHECK(dg_nipkow_receive(d,wave,WINDOW,a));
        CHECK(fabs(dg_nipkow_phase(d)-(750+delta-.25))<1e-10);
        dg_nipkow_destroy(d);
    }
}

static void flux(void) {
    for (size_t i=0;i<PIXELS;i++) image[i]=1;
    for (int j=1;j<=2;j++) {
        dg_nipkow_config c={750,0,.3*j,0};
        double area=acos(-1)*.15*j*.15*j;
        dg_nipkow *tx=dg_nipkow_create(c,image),*rx=dg_nipkow_create(c,NULL);
        CHECK(tx && rx);
        CHECK(dg_nipkow_transmit(tx,wave,WINDOW));
        for (int k=0;k<30;k++) {
            CHECK(wave[k*256]==0 && wave[k*256+255]==0);
            CHECK(fabs(wave[k*256+128]-3.3*area)<1e-13);
        }
        // A unit optical impulse paints only one moving aperture on the receiver.
        memset(wave,0,sizeof wave);
        memset(a,0,sizeof a);
        wave[128]=1;
        CHECK(dg_nipkow_receive(rx,wave,WINDOW,a));
        double energy=0,x=0,y=0;
        for (size_t i=0;i<PIXELS;i++) {
            energy+=a[i];
            x+=a[i]*((i%DG_NIPKOW_WIDTH+.5)/10);
            y+=a[i]*((i/DG_NIPKOW_WIDTH+.5)/10);
        }
        CHECK(fabs(energy*.01*DG_NIPKOW_RATE-area)<1e-12);
        double angle=acos(-1)/(30*256);
        CHECK(fabs(x/energy-(245.15*cos(angle)-223.3))<1e-10);
        CHECK(fabs(y/energy-(22.4-245.15*sin(angle)))<1e-10);
        dg_nipkow_destroy(tx);
        dg_nipkow_destroy(rx);
    }
}

static void blocks(void) {
    dg_nipkow_config c={750,.13,.62,12000};
    for (size_t i=0;i<PIXELS;i++) image[i]=(i%137)/137.;
    dg_nipkow *tx=dg_nipkow_create(c,image),*tx2=dg_nipkow_create(c,image);
    c.rpm=749;
    dg_nipkow *rx=dg_nipkow_create(c,NULL),*rx2=dg_nipkow_create(c,NULL);
    CHECK(tx && tx2 && rx && rx2);
    memset(a,0,sizeof a);
    CHECK(dg_nipkow_transmit(tx,wave,WINDOW));
    CHECK(dg_nipkow_receive(rx,wave,WINDOW,a));
    for (size_t i=0;i<WINDOW;i+=31) {
        size_t n=WINDOW-i<31 ? WINDOW-i : 31;
        CHECK(dg_nipkow_transmit(tx2,chunked+i,n));
        CHECK(dg_nipkow_receive(rx2,chunked+i,n,b));
    }
    CHECK(!memcmp(wave,chunked,sizeof wave) && !memcmp(a,b,sizeof a));
    double invalid[]={1,NAN};
    CHECK(!dg_nipkow_receive(rx,invalid,2,a));
    CHECK(!dg_nipkow_receive(rx,wave,SIZE_MAX,a));
    CHECK(!dg_nipkow_transmit(tx,wave,SIZE_MAX));
    CHECK(dg_nipkow_phase(rx)==dg_nipkow_phase(rx2));
    CHECK(!dg_nipkow_transmit(rx,wave,1) && !dg_nipkow_receive(tx,wave,1,a));
    dg_nipkow_destroy(tx);
    dg_nipkow_destroy(tx2);
    dg_nipkow_destroy(rx);
    dg_nipkow_destroy(rx2);
    image[15]=INFINITY;
    CHECK(!dg_nipkow_create(c,image));
    c.diameter_mm=.71;
    CHECK(!dg_nipkow_create(c,NULL));
    c.diameter_mm=.62;
    c.rpm=NAN;
    CHECK(!dg_nipkow_create(c,NULL));
}

int main(void) {
    geometry();
    flux();
    blocks();
    return 0;
}
