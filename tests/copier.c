#include "degraded/copier.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static const dg_copy_pose centred={0,0,1};
static const dg_copier clean={.dots_per_mm=10,.threshold=.5,.transfer=1,.paper=1};

static void tone(void) {
    dg_copier c=clean;
    const double input[]={0,.25,.5,.75,1};
    const double smooth[]={0,.15625,.5,.84375,1};
    double out[5];
    CHECK(dg_copier_print(&c,5,1,input,0,out));
    for (int i=0;i<5;i++) CHECK(out[i]==(i>2));
    c.transition=1;
    CHECK(dg_copier_print(&c,5,1,input,0,out));
    for (int i=0;i<5;i++) CHECK(out[i]==smooth[i]);
    c.transfer=.75;
    c.toner=.1;
    c.paper=.9;
    c.fuse_mm=.8;
    CHECK(dg_copier_print(&c,1,1,input,0,out));
    CHECK(fabs(out[0]-.3)<1e-12);
    CHECK(!dg_copier_print(&c,5,0,input,0,out));
    CHECK(!dg_copier_read(&c,5,1,out,centred,0,out));
    CHECK(!dg_copier_read(&c,5,1,input,(dg_copy_pose){0},0,out));
    CHECK(!dg_copier_read(&c,1,1,(double[]){NAN},centred,0,out));
    CHECK(!dg_copier_print(&c,1,1,(double[]){1.1},0,out));
    c.optics_mm=INFINITY;
    CHECK(!dg_copier_read(&c,1,1,input,centred,0,out));
}

static void coordinates(void) {
    dg_copier c=clean;
    double page[9*17],scan[9*17],print[9*17];
    for (int i=0;i<9*17;i++) page[i]=1;
    page[9+1]=0;
    c.glass=(dg_copy_spot){.5,.4,.01,1};
    CHECK(dg_copier_read(&c,9,17,page,(dg_copy_pose){.15,.1,1},5,scan));
    CHECK(fabs(scan[2*9+2]-.5)<1e-14 && fabs(scan[2*9+3]-.5)<1e-14);
    CHECK(scan[4*9+5]==0 && scan[9+1]==1);
    CHECK(dg_copier_read(&c,9,17,page,centred,6,scan));
    CHECK(scan[4*9+5]==0 && scan[9+1]==0);
    c.drum=(dg_copy_spot){.7,.2,.02,.8};
    CHECK(!dg_copier_print(&c,9,17,scan,1,print));
    c.drum_pitch_mm=.6;
    CHECK(dg_copier_print(&c,9,17,scan,1,print));
    for (int y=0;y<17;y++) {
        if (y%6==2) CHECK(fabs(print[y*9+7]-.2)<1e-14);
        else CHECK(print[y*9+7]>.9999);
    }
}

static void repeat(void) {
    dg_copier c=clean;
    c.paper=.9;
    c.texture=.05;
    c.read_noise=.01;
    double blank[128],a[128],b[128],scan[128],again[128];
    for (int i=0;i<128;i++) blank[i]=1;
    CHECK(dg_copier_print(&c,16,8,blank,42,a));
    CHECK(dg_copier_print(&c,16,8,blank,43,b));
    CHECK(memcmp(a,b,sizeof a));
    CHECK(dg_copier_read(&c,16,8,a,centred,42,scan));
    CHECK(dg_copier_read(&c,16,8,a,centred,42,again));
    CHECK(!memcmp(scan,again,sizeof scan));
    CHECK(dg_copier_read(&c,16,8,a,centred,43,again));
    CHECK(memcmp(scan,again,sizeof scan));
    for (int i=0;i<128;i++) CHECK(fabs(again[i]-a[i])<=.01);
    CHECK(dg_copier_print(&c,16,8,blank,42,b));
    CHECK(!memcmp(a,b,sizeof a));
}

// A linear optical loop admits a closed form away from the boundary.
static void contrast(void) {
    dg_copier c=clean;
    c.optics_mm=.08;
    double a[512],b[512],omega=acos(-1)/8,sum=0,gain=0;
    for (int x=0;x<512;x++) a[x]=.5+.4*cos(omega*x);
    for (int k=-3;k<=3;k++) {
        double weight=exp(-k*k/(2*.8*.8));
        sum+=weight;
        gain+=weight*cos(omega*k);
    }
    for (int n=1;n<=50;n++) {
        CHECK(dg_copier_read(&c,512,1,a,centred,0,b));
        CHECK(fabs(b[256]-(.5+.4*pow(gain/sum,n)))<1e-12);
        memcpy(a,b,sizeof a);
    }
}

int main(void) {
    tone();
    coordinates();
    repeat();
    contrast();
    return 0;
}
