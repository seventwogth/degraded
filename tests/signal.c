#include "degraded/signal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static void test_rc(void) {
    dg_graph *g = dg_graph_create(24000000);
    CHECK(g && dg_graph_rate(g)==24000000);
    dg_node rc=dg_lowpass_rc(g,DG_INPUT,620,510e-12);
    double impulse[128]={1}, response[128];
    dg_probe p={rc,response};
    CHECK(dg_render(g,impulse,128,&p,1));
    double tau=620*510e-12*24000000;
    for (int i=0;i<128;i++)
        CHECK(fabs(response[i]-(exp(-i/tau)-exp(-(i+1)/tau))) < 1e-14);
    dg_graph_reset(g);
    for (int i=0;i<128;i++) impulse[i]=1;
    CHECK(dg_render(g,impulse,128,&p,1));
    for (int i=0;i<128;i++)
        CHECK(fabs(response[i]+exp(-(i+1)/tau)-1)<1e-14);
    dg_graph_destroy(g);
}

static void test_sine(void) {
    dg_graph *g=dg_graph_create(48000);
    dg_node gen=dg_sine(g,3000,0.5);
    dg_node rc=dg_lowpass_rc(g,gen,1000,100e-9);
    double out[512];
    dg_probe p={rc,out};
    CHECK(dg_render(g,NULL,512,&p,1));
    // Compare the settled waveform with the complex response of the discrete RC.
    double omega=acos(-1.0)/8, b=exp(-1.0/4.8);
    double re=1-b*cos(omega), im=b*sin(omega);
    for (int i=256;i<512;++i) {
        double expected=0.5*(1-b)*(re*sin(i*omega)-im*cos(i*omega))/(re*re+im*im);
        CHECK(fabs(out[i]-expected)<1e-13);
    }
    dg_graph_destroy(g);
}

static void test_feedback(void) {
    dg_graph *g=dg_graph_create(100);
    dg_node delay=dg_delay(g,DG_INPUT,3);
    dg_node sum=dg_mix(g,DG_INPUT,1,delay,0.5);
    CHECK(dg_delay_connect(g,delay,sum));
    double x[10]={1}, out[10];
    dg_probe p={sum,out};
    CHECK(dg_render(g,x,10,&p,1));
    for (int i=0;i<10;i++)
        CHECK(out[i]==(i%3 ? 0 : ldexp(1.0,-i/3)));
    CHECK(!dg_delay_connect(g,delay,DG_INPUT));
    CHECK(dg_delay(g,sum,1)==DG_INVALID);
    dg_graph_reset(g);
    CHECK(dg_delay_connect(g,delay,DG_INPUT));
    CHECK(dg_render(g,x,10,&p,1));
    CHECK(out[0]==1 && out[3]==0.5 && out[6]==0);
    dg_graph_destroy(g);
}

static void test_switch(void) {
    dg_graph *g=dg_graph_create(100);
    dg_node tone=dg_sine(g,7,1);
    dg_node cut=dg_switch(g,tone,DG_INPUT,3,5);
    double x[12],y[12];
    dg_probe p[]={{tone,x},{cut,y}};
    CHECK(dg_render(g,NULL,12,p,2));
    for (int i=0;i<12;i++) {
        CHECK(fabs(x[i]-sin(2*acos(-1.)*7*i/100))<1e-14);
        CHECK(y[i]==(i>=3 && i<8 ? 0 : x[i]));
    }
    CHECK(dg_switch(g,tone,DG_INPUT,0,1)==DG_INVALID);
    dg_graph_reset(g);
    for (int i=0;i<12;i++) {
        double v;
        CHECK(dg_render(g,NULL,1,&(dg_probe){cut,&v},1));
        CHECK(v==y[i]);
    }
    dg_graph_destroy(g);
}

static void test_blocks(void) {
    enum { N=1031 };
    dg_graph *g=dg_graph_create(44100);
    dg_node sine=dg_sine(g,441,0.4);
    dg_node noise=dg_noise(g,45234,0.02);
    dg_node signal=dg_mix(g,sine,1,noise,1);
    dg_node delayed=dg_delay(g,signal,23);
    dg_node echo=dg_mix(g,signal,1,delayed,0.2);
    dg_node filter=dg_lowpass_rc(g,echo,750,1e-6);
    for (int i=0;i<12;i++) CHECK(dg_noise(g,0,1)!=DG_INVALID);
    double original[N], out[N], probe[N], copy[N];
    dg_probe p={filter,original};
    CHECK(dg_render(g,NULL,N,&p,1));
    CHECK(original[0]!=0);
    for (size_t step=1;step<=2048;step*=2) {
        dg_graph_reset(g);
        for (size_t i=0;i<N;i+=step) {
            CHECK(dg_graph_position(g)==i);
            size_t n=step<N-i ? step : N-i;
            dg_probe points[]={{noise,probe+i},{filter,out+i},{filter,copy+i}};
            CHECK(dg_render(g,NULL,n,points,3));
        }
        CHECK(dg_graph_position(g)==N);
        CHECK(!memcmp(original,out,sizeof out) && !memcmp(out,copy,sizeof out));
        for (int i=0;i<N;i++) CHECK(probe[i]>=-0.02 && probe[i]<0.02);
    }
    dg_graph_destroy(g);
}

static void test_video_mix(void) {
    const double voltage[]={0,1,2,3,4,5,6,7};
    dg_waveform b={voltage,8,1.25,-1};
    CHECK(dg_voltage_at(&b,0)==0 && dg_voltage_at(&b,8)==0);
    CHECK(dg_voltage_at(&b,2)==1.5 && dg_voltage_at(&b,4)==4);
    const dg_mix_point curve[]={{1,0},{3,1},{7,.5}};
    double one[9],split[9];
    for (size_t i=0;i<9;++i) one[i]=split[i]=.25;
    dg_mix_block(one,9,0,&b,curve,3);
    dg_mix_block(split,3,0,&b,curve,3);
    dg_mix_block(split+3,6,3,&b,curve,3);
    CHECK(!memcmp(one,split,sizeof one));
    CHECK(one[0]==.25 && one[2]==.875 && one[3]==2.75);
    CHECK(one[4]==.875*4+.125*.25 && one[8]==.125);
    CHECK(dg_mix_balance(curve+2,1,0)==.5);
}

static void test_errors(void) {
    CHECK(!dg_graph_create(0));
    dg_graph *g=dg_graph_create(1);
    CHECK(dg_sine(g,0.5,1)==DG_INVALID);
    CHECK(dg_noise(g,0,-1)==DG_INVALID);
    CHECK(dg_switch(g,DG_INVALID,DG_INPUT,1,1)==DG_INVALID);
    CHECK(dg_switch(g,DG_INPUT,DG_INVALID,1,1)==DG_INVALID);
    CHECK(dg_switch(g,DG_INPUT,DG_INPUT,0,0)==DG_INVALID);
    CHECK(dg_switch(g,DG_INPUT,DG_INPUT,UINT64_MAX,1)==DG_INVALID);
    CHECK(dg_mix(g,1,1,DG_INPUT,1)==DG_INVALID);
    CHECK(dg_delay(g,DG_INPUT,SIZE_MAX)==DG_INVALID);
    CHECK(dg_delay(g,DG_INPUT,0)==DG_INVALID);
    CHECK(!dg_delay_connect(g,DG_INPUT,DG_INPUT));
    CHECK(dg_lowpass_rc(g,DG_INPUT,-1,1)==DG_INVALID);
    CHECK(dg_lowpass_rc(g,DG_INPUT,NAN,1)==DG_INVALID);
    CHECK(dg_lowpass_rc(g,DG_INPUT,1,INFINITY)==DG_INVALID);
    double x[]={0,NAN}, y[]={7,9};
    dg_probe p={DG_INPUT,y};
    CHECK(!dg_render(g,x,2,&p,1));
    CHECK(y[0]==7 && y[1]==9);
    CHECK(!dg_render(g,NULL,1,NULL,1));
    CHECK(!dg_render(g,NULL,SIZE_MAX,NULL,0));
    CHECK(!dg_render(g,NULL,1,&(dg_probe){DG_INVALID,y},1));
    CHECK(!dg_render(g,NULL,1,&(dg_probe){DG_INPUT,NULL},1));
    CHECK(dg_render(g,NULL,0,NULL,0));
    CHECK(dg_graph_position(g)==0);
    CHECK(dg_render(g,NULL,2,NULL,0) && dg_graph_position(g)==2);
    dg_graph_destroy(g);
}

static void test_strict(void) {
    for (int unstable=0;unstable<=1;unstable++) {
        dg_graph *g=dg_graph_create(24);
        dg_node delay=dg_delay(g,DG_INPUT,1);
        dg_node sum=dg_mix(g,DG_INPUT,1,delay,unstable ? 2 : .5);
        CHECK(dg_delay_connect(g,delay,sum));
        double x[1026]={1},out[1026]={0};
        dg_fault f;
        dg_probe p={sum,out};
        CHECK(dg_render_strict(g,x,31,NULL,0,&f));
        p.samples=out+31;
        CHECK(dg_render_strict(g,NULL,995,&p,1,&f)==!unstable);
        if (unstable) {
            CHECK(f.node==sum && f.sample==1024 && dg_graph_position(g)==1024);
            CHECK(out[1023]==0x1p1023 && out[1024]==0);
            CHECK(!dg_render(g,NULL,1,NULL,0));
        } else CHECK(out[31]==0x1p-31 && f.node==DG_INVALID);
        dg_graph_reset(g);
        CHECK(dg_render_strict(g,x,1026,NULL,0,&f)==!unstable);
        if (unstable) CHECK(f.node==sum && f.sample==1024);
        dg_graph_destroy(g);
    }
}

int main(void) {
    test_strict();
    test_rc();
    test_sine();
    test_feedback();
    test_switch();
    test_blocks();
    test_video_mix();
    test_errors();
    puts("signal tests passed");
    return 0;
}
