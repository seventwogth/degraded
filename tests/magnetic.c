#include "degraded/magnetic.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static void test_history(void) {
    dg_magnetic_cell a={0},b={0};
    CHECK(dg_magnetic_level(&a)==0);
    CHECK(dg_magnetic_step(&a,3)==1 && dg_magnetic_step(&b,-3)==-1);
    double m=dg_magnetic_step(&a,0);
    CHECK(m>.9 && m<1 && dg_magnetic_step(&b,0)==-m);
    CHECK(dg_magnetic_step(&a,0)==m);
    dg_magnetic_step(&a,.6);
    dg_magnetic_step(&a,-.6);
    dg_magnetic_step(&b,.6);
    dg_magnetic_step(&b,-.6);
    CHECK(dg_magnetic_step(&a,0)>0 && dg_magnetic_step(&b,0)<0);
    dg_magnetic_cell weak=a;
    CHECK(dg_magnetic_expose(&weak,0,.7,16)>dg_magnetic_expose(&b,0,.7,16));
    double erased=dg_magnetic_expose(&a,0,3,16);
    CHECK(fabs(erased)<.005 && dg_magnetic_expose(&b,0,3,16)==erased);
    CHECK(!memcmp(&a,&b,sizeof a));
}

static void test_loops(void) {
    dg_magnetic_cell a={0},b={0};
    double path[]={3,-1.4,.8,-.3,.8,-1.4,3,0};
    double h=0;
    dg_magnetic_cell at_low={0},at_high={0};
    for (size_t i=0;i<sizeof path/sizeof *path;++i) {
        double next=path[i];
        dg_magnetic_step(&a,next);
        for (int j=1;j<32;++j) dg_magnetic_step(&b,h+(next-h)*j/32);
        dg_magnetic_step(&b,next);
        CHECK(!memcmp(&a,&b,sizeof a));
        if (i==1) at_low=a;
        if (i==2) at_high=a;
        if (i==4) CHECK(!memcmp(&a,&at_high,sizeof a));
        if (i==5) CHECK(!memcmp(&a,&at_low,sizeof a));
        h=next;
    }
    dg_magnetic_cell copy=a;
    double y=dg_magnetic_expose(&a,.4,2,16);
    for (int i=0;i<32;++i)
        dg_magnetic_step(&copy,(.4+(i%2 ? -2 : 2))*(1-i/32.0));
    CHECK(y==dg_magnetic_step(&copy,0));
    CHECK(!memcmp(&a,&copy,sizeof a));
}

static void test_limits(void) {
    dg_magnetic_cell cell={0};
    CHECK(dg_magnetic_expose(&cell,.1,0,1)==0);
    CHECK(dg_magnetic_step(&cell,1)>.1);
    dg_magnetic_cell previous=cell;
    CHECK(isnan(dg_magnetic_step(&cell,NAN)));
    CHECK(isnan(dg_magnetic_step(&cell,INFINITY)));
    CHECK(isnan(dg_magnetic_expose(&cell,0,-1,16)));
    CHECK(isnan(dg_magnetic_expose(&cell,0,1,0)));
    CHECK(isnan(dg_magnetic_expose(&cell,DBL_MAX,DBL_MAX,1)));
    CHECK(isnan(dg_magnetic_expose(NULL,1,1,1)));
    CHECK(isnan(dg_magnetic_step(NULL,1)));
    CHECK(isnan(dg_magnetic_level(NULL)));
    CHECK(!memcmp(&previous,&cell,sizeof cell));
}

int main(void) {
    test_history();
    test_loops();
    test_limits();
    return 0;
}
