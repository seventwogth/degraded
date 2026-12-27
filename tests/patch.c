#include "degraded/signal.h"
#include "degraded/pal.h"
#include "pal_channel.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

static const dg_port_spec spec={DG_VOLTS,42,48000,2,-2,2};
static const dg_operator source={.kind=DG_SOURCE},sink={.kind=DG_SINK};

static void invalid(void) {
    dg_patch *p=dg_patch_create(),*other=dg_patch_create();
    CHECK(p && other);
    dg_port a=dg_patch_add(p,"camera",spec,source);
    dg_port b=dg_patch_add(p,"monitor",spec,sink);
    dg_port foreign=dg_patch_add(other,"mic",spec,source);
    CHECK(!dg_patch_connect(p,foreign,b,0) && strstr(dg_patch_error(p),"monitor"));
    CHECK(!dg_patch_connect(p,b,a,0) && strstr(dg_patch_error(p),"direction"));
    CHECK(!dg_patch_compile(p) && strstr(dg_patch_error(p),"monitor.a"));
    CHECK(!dg_patch_add(p,"camera",spec,source).owner);
    CHECK(!dg_patch_add(p,"bad",spec,(dg_operator){.kind=DG_MEMORY,.delay=0}).owner);
    dg_port_spec x=spec;
    x.high=NAN;
    CHECK(!dg_patch_add(p,"level",x,source).owner);
    const char *names[]={"light","other_clock","rate","mono","limit"};
    for (int i=0;i<5;++i) {
        x=spec;
        if (i==0) x.unit=DG_LINEAR_LIGHT;
        if (i==1) ++x.clock_id;
        if (i==2) ++x.rate_hz;
        if (i==3) x.channels=1;
        if (i==4) x.low=-3;
        dg_port bad=dg_patch_add(p,names[i],x,source);
        CHECK(bad.owner && !dg_patch_connect(p,bad,b,0));
        CHECK(strstr(dg_patch_error(p),names[i]) && strstr(dg_patch_error(p),"monitor.a"));
    }
    dg_patch_destroy(p);
    dg_patch_destroy(other);
}

static void stereo(void) {
    dg_patch *p=dg_patch_create();
    dg_port out=dg_patch_add(p,"out",spec,sink);
    dg_port sum=dg_patch_add(p,"sum",spec,(dg_operator){.kind=DG_SUM,.gain={1,-1}});
    dg_port a=dg_patch_add(p,"a",spec,source),b=dg_patch_add(p,"b",spec,source);
    dg_port delayed=dg_patch_add(p,"later",spec,(dg_operator){.kind=DG_MEMORY,.delay=1});
    CHECK(dg_patch_connect(p,sum,out,0) && dg_patch_connect(p,sum,delayed,0));
    CHECK(dg_patch_connect(p,a,sum,0) && dg_patch_connect(p,b,sum,1));
    CHECK(!dg_patch_connect(p,b,sum,0));
    dg_plan *plan=dg_patch_compile(p);
    CHECK(plan && dg_plan_info(plan,delayed)->latency==1 && dg_plan_info(plan,delayed)->history==1);
    CHECK(dg_plan_info(plan,sum)->version==1);
    dg_patch_destroy(p);
    dg_runtime *s=dg_runtime_create(plan);
    double left[]={1,2,-1,1},right[]={.5,-.5,1,0},x[4],y[4],z[4];
    dg_feed feeds[]={{b,right},{a,left}};
    dg_tap taps[]={{out,x},{delayed,y},{sum,z}};
    CHECK(!dg_patch_process(s,2,feeds,1,taps,3));
    CHECK(!dg_patch_process(s,2,(dg_feed[]){{b,right},{b,left}},2,taps,3));
    CHECK(dg_runtime_position(s)==0 && dg_patch_process(s,2,feeds,2,taps,3));
    CHECK(!memcmp(x,z,sizeof x) && x[0]==.5 && x[1]==2.5 && x[2]==-2 && x[3]==1);
    CHECK(y[0]==0 && y[1]==0 && y[2]==.5 && y[3]==2.5);
    dg_runtime_destroy(s);
    dg_plan_destroy(plan);
}

static void compare(double rs,double cap) {
    enum { N=32771 };
    static double input[N],expected[3][N],actual[3][N],probe[N];
    for (int i=0;i<N;++i) input[i]=.4*sin(.17*i)+(i%1536<113 ? -.3 : 0);
    dg_graph *g=dg_graph_create(DG_PAL_RATE);
    dg_node echo=dg_delay(g,DG_INPUT,24);
    dg_node sum=dg_mix(g,DG_INPUT,1,echo,.23);
    dg_node noise=dg_noise(g,28,.055);
    dg_node channel=dg_mix(g,sum,1,noise,1);
    if (cap) channel=dg_lowpass_rc(g,channel,100,cap);
    dg_node sync=dg_lowpass_rc(g,channel,620+rs,510e-12);
    dg_node video=channel;
    if (rs) video=dg_mix(g,channel,620/(620+rs),dg_delay(g,sync,1),rs/(620+rs));
    dg_probe taps[]={{channel,expected[0]},{video,expected[1]},{sync,expected[2]}};
    CHECK(dg_render(g,input,N,taps,3));
    pal_channel ch=pal_channel_compile(28,.23,.055,cap,620,rs,510e-12);
    dg_runtime *s=dg_runtime_create(ch.plan),*copy=dg_runtime_create(ch.plan);
    CHECK(s && copy);
    dg_feed feed={ch.input,input};
    dg_tap only={ch.video,probe};
    CHECK(dg_patch_process(copy,N,&feed,1,&only,1));
    uint32_t seed=1234;
    for (size_t pos=0;pos<N;) {
        seed=1664525u*seed+1013904223u;
        size_t n=pos ? 1+seed%1541 : 1;
        if (n>N-pos) n=N-pos;
        feed.samples=input+pos;
        dg_tap all[]={{ch.channel,actual[0]+pos},{ch.video,actual[1]+pos},{ch.sync,actual[2]+pos}};
        CHECK(dg_patch_process(s,n,&feed,1,all,3));
        pos+=n;
    }
    CHECK(!memcmp(actual,expected,sizeof actual) && !memcmp(actual[1],probe,sizeof probe));
    dg_runtime_reset(s);
    feed.samples=input;
    CHECK(dg_patch_process(s,7,&feed,1,NULL,0));
    feed.samples=input+7;
    CHECK(dg_patch_process(s,N-7,&feed,1,&only,1));
    CHECK(!memcmp(probe,expected[1]+7,(N-7)*sizeof(double)));
    dg_graph_destroy(g);
    dg_runtime_destroy(copy);
    dg_runtime_destroy(s);
    dg_plan_destroy(ch.plan);
}

int main(void) {
    invalid();
    stereo();
    compare(0,0);
    compare(37.5,220e-12);
    return 0;
}
