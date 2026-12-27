#include "frontend.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

static void step(double rise,double load) {
    pal_driver tx;
    CHECK(pal_driver_init(&tx,rise,load));
    double peak=.7*2*load/(75+load);
    double tau=DG_PAL_RATE*rise*1e-9/log(9);
    for (int i=1;i<256;++i)
        CHECK(fabs(pal_drive(&tx,.7)-peak*(1-exp(-i/tau)))<1e-14);
}

static void crossings(void) {
    pal_input in;
    pal_input_init(&in,NULL,NULL);
    pal_pulse pulse;
    double v;
    // Feed the separator directly. No coupling shift from the video tap.
    double touch[]={0,-.15,-.15,-.155,-.149,-.15,0};
    for (size_t i=0;i<sizeof touch/sizeof *touch;++i) {
        CHECK(!pal_input_sample(&in,0,touch[i],&v,&pulse));
        CHECK(!in.low);
    }
    for (int i=0;i<113;++i) CHECK(!pal_input_sample(&in,0,-.3,&v,&pulse));
    CHECK(pal_input_sample(&in,0,0,&v,&pulse));
    CHECK(pulse.fall==7.5 && pulse.rise==120.5 && pulse.quality==1);
    for (int i=0;i<10;++i) CHECK(!pal_input_sample(&in,0,-.3,&v,&pulse));
    CHECK(!pal_input_sample(&in,0,0,&v,&pulse));
}

int main(void) {
    step(20,75);
    step(200,37.5);
    step(500,1000);
    crossings();
    return 0;
}
