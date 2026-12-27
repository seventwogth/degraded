#include "timebase.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static void check_clocks(void) {
    dg_clock a,b;
    CHECK(!dg_clock_init(&a,1,0,0,0));
    CHECK(!dg_clock_init(&a,UINT64_MAX,1,0,0));
    CHECK(!dg_clock_init(&a,1,1,NAN,0));
    CHECK(!dg_clock_init(&a,1,1,0,2001));
    CHECK(dg_clock_init(&a,1,1,50,0));
    CHECK(dg_clock_advance(&a,480000) && a.now.tick==480024 && !a.now.remainder);
    CHECK(dg_clock_advance(&a,7*480000) && a.now.tick==3840192 && !a.now.remainder);
    CHECK(dg_clock_advance(&a,UINT64_C(86400000000)-a.event));
    CHECK(a.now.tick==UINT64_C(86404320000) && !a.now.remainder);

    CHECK(dg_clock_init(&a,1,2,0,0) && dg_clock_init(&b,1,6,0,0));
    CHECK(dg_clock_advance(&a,1) && dg_clock_advance(&b,3) && dg_clock_equal(&a,&b));
    CHECK(dg_clock_advance(&b,1) && !dg_clock_equal(&a,&b));
    CHECK(dg_clock_init(&a,1,1,-100,100));
    CHECK(dg_clock_advance(&a,UINT64_MAX));
    b=a;
    CHECK(!dg_clock_advance(&a,1) && a.event==b.event && dg_clock_equal(&a,&b));
    CHECK(dg_clock_init(&a,1,1,100,-100));
    b=a;
    CHECK(!dg_clock_advance(&a,UINT64_MAX) && !a.event && dg_clock_equal(&a,&b));
    CHECK(dg_clock_init(&a,1,1,0,0) && dg_clock_advance(&a,UINT64_MAX));
    CHECK(a.now.tick==UINT64_MAX && dg_clock_advance(&a,0));

    CHECK(dg_clock_init(&a,709379,3840000,10,-50));
    b=a;
    for (int i=0;i<3840000;i++) CHECK(dg_clock_advance(&a,1));
    CHECK(dg_clock_advance(&b,3840000) && dg_clock_equal(&a,&b));
}

// Batch probe for the independent Fraction reference. The last argument
// partitions time into preview intervals without rendering any pictures.
int main(int argc,char **argv) {
    if (argc==1) { check_clocks(); return 0; }
    CHECK(argc==2 && !strcmp(argv[1],"--probe"));
    uint64_t num,den,events,block;
    double local,reference;
    int read;
    while ((read=scanf("%"SCNu64" %"SCNu64" %lf %lf %"SCNu64" %"SCNu64,
                       &num,&den,&local,&reference,&events,&block))==6) {
        dg_clock c;
        CHECK(block && dg_clock_init(&c,num,den,local,reference));
        while (c.event<events) {
            uint64_t n=events-c.event;
            CHECK(dg_clock_advance(&c,n<block ? n : block));
        }
        printf("%"PRIu64" %"PRIu64" %"PRIu64" %"PRIu64"\n",
               c.event,c.now.tick,c.now.remainder,c.denominator);
    }
    CHECK(read==EOF);
    return 0;
}
