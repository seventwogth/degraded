#include "degraded/xy.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

enum { S=DG_XY_SIZE, N=DG_XY_PIXELS };
static double a[N],b[N],c[N],e[N];
static const dg_xy_config config={48000,.008,1.2,0};

static double total(const double *plane) {
    double sum=0;
    for (int i=0;i<N;i++) sum+=plane[i];
    return sum;
}

static void stationary(void) {
    dg_xy *d=dg_xy_create(config);
    double xy[2*384]={0};
    CHECK(d && dg_xy_begin(d,384,a,b));
    CHECK(dg_xy_draw(d,xy,NULL,384));
    // An 8 ms exposure of a constant beam from a cold start, tau = 8 ms.
    double dose=.008,tail=dose*(1-exp(-1));
    CHECK(fabs(total(a)-dose)<1e-14);
    CHECK(fabs(total(b)-(dose-tail))<1e-14);
    CHECK(a[255*S+255]==a[256*S+256]);
    double variance=0;
    for (int i=0;i<N;i++) variance+=a[i]*pow(i%S-255.5,2);
    CHECK(fabs(variance/dose-1.2*1.2)<.001);
    for (int frame=0;frame<5;frame++) {
        CHECK(dg_xy_begin(d,384,a,b));
        CHECK(dg_xy_draw(d,NULL,NULL,384));
        CHECK(total(a)==0);
        CHECK(fabs(total(b)-tail*(1-exp(-1)))<1e-14);
        tail*=exp(-1);
    }
    dg_xy_destroy(d);
}

static void flyback(void) {
    double xy[]={-.75,.25,.75,.25};
    double z[]={0,1};
    dg_xy *d=dg_xy_create(config);
    CHECK(d && dg_xy_begin(d,2,a,b));
    CHECK(dg_xy_draw(d,xy,z,2));
    CHECK(fabs(total(a)-1./48000)<1e-15);
    // The bright segment spans 384 pixels even though there are only two points.
    for (int x=72;x<440;x++) {
        double sum=0;
        for (int y=0;y<S;y++) sum+=a[y*S+x];
        CHECK(fabs(sum*48000*384-1)<1e-7);
    }
    CHECK(a[191*S+256]>0 && a[320*S+256]==0);
    CHECK(dg_xy_begin(d,2,a,b));
    z[1]=0;
    CHECK(dg_xy_draw(d,xy,z,2));
    CHECK(total(a)==0 && total(b)>0);
    dg_xy_destroy(d);
    double edge[]={1,0};
    d=dg_xy_create(config);
    CHECK(d && dg_xy_begin(d,1,a,b) && dg_xy_draw(d,edge,NULL,1));
    CHECK(fabs(total(a)*48000-.5)<1e-5);
    dg_xy_destroy(d);
}

static void partition(void) {
    dg_xy_config cfg=config;
    cfg.bandwidth_hz=3200;
    dg_xy *d=dg_xy_create(cfg),*other=dg_xy_create(cfg);
    double xy[240],z[120];
    for (int i=0;i<120;i++) {
        xy[2*i]=.7*sin(.1*i);
        xy[2*i+1]=.7*cos(.1*i);
        z[i]=i%5*.25;
    }
    CHECK(d && other && dg_xy_begin(d,120,a,b) && dg_xy_begin(other,120,c,e));
    CHECK(dg_xy_draw(d,xy,z,120));
    for (int i=0;i<120;i+=15) CHECK(dg_xy_draw(other,xy+2*i,z+i,15));
    CHECK(!memcmp(a,c,sizeof a) && !memcmp(b,e,sizeof b));
    // Reopening the shutter must neither reset the spot nor lose stored energy.
    dg_xy_destroy(other);
    other=dg_xy_create(cfg);
    double energy=0,light=0;
    for (int i=0;i<120;i+=30) {
        CHECK(dg_xy_begin(other,30,c,e) && dg_xy_draw(other,xy+2*i,z+i,30));
        energy+=total(c);
        light+=total(e);
    }
    CHECK(fabs(energy-total(a))<1e-14 && fabs(light-total(b))<1e-14);
    CHECK(dg_xy_begin(d,120,a,b) && dg_xy_begin(other,120,c,e));
    CHECK(dg_xy_draw(d,NULL,NULL,120) && dg_xy_draw(other,NULL,NULL,120));
    for (int i=0;i<N;i++) CHECK(fabs(b[i]-e[i])<1e-17);
    dg_xy_destroy(d);
    dg_xy_destroy(other);
}

static void invalid(void) {
    CHECK(!dg_xy_create((dg_xy_config){48000,NAN,1,0}));
    CHECK(!dg_xy_create((dg_xy_config){48000,.01,4.01,0}));
    CHECK(!dg_xy_create((dg_xy_config){48000,.01,1,24001}));
    dg_xy *d=dg_xy_create(config);
    double xy[]={0,0,1,0},bad[]={0,0,0,INFINITY},z[]={.25,-1};
    CHECK(d && !dg_xy_begin(d,0,a,b) && !dg_xy_begin(d,2,a,a));
    CHECK(dg_xy_begin(d,2,a,b) && !dg_xy_begin(d,2,c,e));
    CHECK(!dg_xy_draw(d,bad,NULL,2) && !dg_xy_draw(d,xy,z,2));
    CHECK(!dg_xy_draw(d,NULL,z,2) && !dg_xy_draw(d,xy,NULL,3));
    CHECK(dg_xy_remaining(d)==2 && !total(a) && !total(b));
    CHECK(dg_xy_draw(d,xy,NULL,2) && !dg_xy_remaining(d));
    dg_xy_destroy(d);
}

int main(void) {
    stationary();
    flyback();
    partition();
    invalid();
    return 0;
}
