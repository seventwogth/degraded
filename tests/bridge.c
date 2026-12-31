#include "degraded/bridge.h"
#include "sampling_clock.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

enum { N=4097 };
static double input[N],whole[2*N],split[2*N];

static size_t feed(dg_bridge *b,double *out,bool random) {
    uint32_t seed=17;
    size_t i=0,j=0;
    for (;;) {
        seed=seed*1664525u+1013904223u;
        size_t n=random ? 1+(seed>>24) : N;
        if (n>N-i) n=N-i;
        size_t cap=random ? 1+seed%79 : 2*N;
        dg_transfer r;
        CHECK(dg_bridge_process(b,input+i,n,i+n==N,out+j,cap,&r));
        CHECK(r.consumed<=n && r.produced<=cap);
        CHECK(r.consumed || r.produced || r.finished);
        i+=r.consumed;
        j+=r.produced;
        if (r.finished) break;
    }
    CHECK(i==N);
    dg_transfer r;
    CHECK(dg_bridge_process(b,NULL,0,true,out,1,&r) && r.finished && !r.produced);
    CHECK(!dg_bridge_process(b,input,1,false,out,1,&r));
    return j;
}

static void tests(void) {
    for (int i=0;i<N;++i) input[i]=sin(.3*i);
    input[0]=-0.;
    CHECK(!dg_bridge_create(3,1,0,3,0));
    dg_bridge *b=dg_bridge_create(1,1,0,1,0);
    CHECK(b && !dg_bridge_latency(b) && !dg_bridge_target(b,1));
    CHECK(feed(b,whole,true)==N && !memcmp(input,whole,sizeof input));
    dg_bridge_destroy(b);
    unsigned steps[]={10001,20000,9999,5000};
    for (int i=0;i<4;++i) {
        unsigned step=steps[i];
        b=dg_bridge_create(step,10000,73,step,0);
        CHECK(b && dg_bridge_latency(b)==32);
        size_t n=feed(b,whole,false);
        CHECK(n==(N*10000-73+step-1)/step);
        dg_bridge_destroy(b);
        b=dg_bridge_create(step,10000,73,step,0);
        CHECK(feed(b,split,true)==n && !memcmp(whole,split,n*sizeof(double)));
        dg_bridge_destroy(b);
    }
    b=dg_bridge_create(1000,1000,0,1100,1);
    dg_transfer r;
    CHECK(!dg_bridge_target(b,1101));
    CHECK(dg_bridge_process(b,input,32,false,whole,1,&r) && r.consumed==32 && !r.produced);
    CHECK(dg_bridge_process(b,input+32,1,false,whole,1,&r) && r.consumed==1 && r.produced==1);
    CHECK(dg_bridge_target(b,1100));
    CHECK(dg_bridge_process(b,input+33,N-33,true,whole+1,999,&r) && r.produced==999);
    for (int i=40;i<1000;++i) {
        int k=i>101 ? 100 : i-1;
        double t=i+(k*(k+1)/2+(i-1-k)*100)/1000.;
        CHECK(fabs(whole[i]-sin(.3*t))<.0001);
    }
    dg_bridge_destroy(b);
    b=dg_bridge_create(2,1,0,2,0);
    CHECK(dg_bridge_process(b,NULL,0,true,NULL,0,&r) && r.finished);
    dg_bridge_destroy(b);
}

int main(int argc,char **argv) {
    if (argc==1) { tests(); return 0; }
    CHECK(argc==2 && !strcmp(argv[1],"--probe"));
    unsigned step,den,phase,n;
    while (scanf("%u%u%u%u",&step,&den,&phase,&n)==4) {
        CHECK(n<=N);
        for (unsigned i=0;i<n;++i) CHECK(scanf("%lf",&input[i])==1);
        dg_bridge *b=dg_bridge_create(step,den,phase,step,0);
        dg_transfer r;
        CHECK(b && dg_bridge_process(b,input,n,true,whole,2*N,&r) && r.finished);
        for (size_t i=0;i<r.produced;++i) {
            double t=(double)(i*step+phase)/den;
            printf("%.17g %.17g\n",whole[i],dg_voltage_fraction(input,n,(size_t)t,t-(size_t)t));
        }
        dg_bridge_destroy(b);
    }
    return 0;
}
