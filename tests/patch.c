#include "degraded/signal.h"
#include "degraded/pal.h"
#include "degraded/bridge.h"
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

static void cycles(void) {
    dg_patch *p=dg_patch_create();
    dg_port out=dg_patch_add(p,"monitor",spec,sink);
    dg_port sum=dg_patch_add(p,"mix",spec,(dg_operator){.kind=DG_SUM,.gain={1,.5}});
    dg_port d=dg_patch_add(p,"delay",spec,(dg_operator){.kind=DG_MEMORY,.delay=1});
    dg_operator rc={.kind=DG_RC,.rc={620,510e-12}};
    dg_port filter=dg_patch_add(p,"filter",spec,rc);
    // The legal loop via delay must not hide a second, instantaneous one.
    CHECK(dg_patch_connect(p,sum,out,0) && dg_patch_connect(p,d,sum,0));
    CHECK(dg_patch_connect(p,sum,d,0) && dg_patch_connect(p,filter,sum,1));
    CHECK(dg_patch_connect(p,sum,filter,0));
    CHECK(!dg_patch_compile(p));
    CHECK(!strcmp(dg_patch_error(p),"instantaneous cycle: mix.out -> filter.a -> mix.b"));
    dg_patch_destroy(p);

    p=dg_patch_create();
    dg_port first=dg_patch_add(p,"first",spec,rc),last=first;
    for (int i=0;i<64;++i) {
        char name[48];
        snprintf(name,sizeof name,"stage%d",i);
        dg_port next=dg_patch_add(p,name,spec,rc);
        CHECK(dg_patch_connect(p,last,next,0));
        last=next;
    }
    CHECK(dg_patch_connect(p,last,first,0) && !dg_patch_compile(p));
    CHECK(strstr(dg_patch_error(p),"stage62.a -> stage63.a -> first.a"));
    dg_patch_destroy(p);

    p=dg_patch_create();
    first=dg_patch_add(p,"self",spec,rc);
    CHECK(dg_patch_connect(p,first,first,0) && !dg_patch_compile(p));
    CHECK(strstr(dg_patch_error(p),"self.out -> self.a"));
    dg_patch_destroy(p);
}

static void feedback(size_t delay,bool cascade) {
    enum { N=8195 };
    static double in[2*N],expected[2*N],out[2*N],past[2*N];
    const size_t blocks[]={N,1,7,31,767,768,1535,1536,4096,0};
    in[0]=1;
    in[9]=-.5;
    for (size_t j=0;j<2*N;++j)
        expected[j]=in[j]+(j>=2*delay ? -.5*expected[j-2*delay] : 0);
    for (int reverse=0;reverse<2;++reverse) {
        dg_patch *p=dg_patch_create();
        dg_port input={0},sum={0},d={0},tail={0};
        for (int i=0;i<2;++i) {
            if (i==reverse) {
                input=dg_patch_add(p,"in",spec,source);
                sum=dg_patch_add(p,"sum",spec,(dg_operator){.kind=DG_SUM,.gain={1,-.5}});
            } else {
                d=dg_patch_add(p,"ring",spec,(dg_operator){.kind=DG_MEMORY,.delay=delay-cascade});
                tail=cascade ? dg_patch_add(p,"last",spec,(dg_operator){.kind=DG_MEMORY,.delay=1}) : d;
            }
        }
        dg_port from[]={input,tail,sum,d},to[]={sum,sum,d,tail};
        int edges=cascade ? 4 : 3;
        for (int i=0;i<edges;++i) {
            int k=reverse ? edges-i-1 : i;
            CHECK(dg_patch_connect(p,from[k],to[k],k==1));
        }
        dg_plan *plan=dg_patch_compile(p);
        dg_patch_destroy(p);
        dg_runtime *s=dg_runtime_create(plan);
        CHECK(s);
        for (size_t k=0;k<sizeof blocks/sizeof *blocks;++k) {
            dg_runtime_reset(s);
            uint32_t seed=42;
            for (size_t pos=0;pos<N;) {
                seed=1664525u*seed+1013904223u;
                size_t n=blocks[k] ? blocks[k] : 1+seed%2048;
                if (n>N-pos) n=N-pos;
                dg_feed feed={input,in+2*pos};
                dg_tap taps[]={{sum,out+2*pos},{tail,past+2*pos}};
                CHECK(dg_patch_process(s,n,&feed,1,taps,2));
                pos+=n;
            }
            CHECK(dg_runtime_position(s)==N && !memcmp(out,expected,sizeof out));
            for (size_t j=0;j<2*delay;++j) CHECK(past[j]==0);
            CHECK(!memcmp(past+2*delay,expected,(N-delay)*2*sizeof(double)));
        }
        dg_runtime_destroy(s);
        dg_plan_destroy(plan);
    }
}

static void crossing(void) {
    dg_patch *a=dg_patch_create(),*b=dg_patch_create();
    dg_port_spec slow=spec;
    ++slow.clock_id;
    slow.rate_hz/=2;
    dg_port tx=dg_patch_add(a,"tx",spec,source);
    dg_port rx=dg_patch_add(b,"rx",slow,source),out=dg_patch_add(b,"out",slow,sink);
    CHECK(dg_patch_connect(b,rx,out,0));
    dg_plan *pa=dg_patch_compile(a),*pb=dg_patch_compile(b);
    dg_patch_destroy(a);
    dg_patch_destroy(b);
    CHECK(pa && pb && !dg_bridge_between(pa,rx,pb,rx) && !dg_bridge_between(pa,tx,pb,out));
    dg_bridge *q=dg_bridge_between(pa,tx,pb,rx);
    CHECK(q && dg_bridge_latency(q)==32);
    enum { N=257, M=(N+1)/2 };
    double x[2*N],buffer[2*N],y[2*M],chunk[14];
    for (int i=0;i<N;++i) {
        x[2*i]=sin(.2*i);
        x[2*i+1]=cos(.1*i);
    }
    dg_runtime *src=dg_runtime_create(pa),*dst=dg_runtime_create(pb);
    CHECK(src && dst);
    CHECK(dg_patch_process(src,N,&(dg_feed){tx,x},1,&(dg_tap){tx,buffer},1));
    size_t i=0,j=0;
    dg_transfer r;
    CHECK(dg_bridge_process(q,buffer,32,false,chunk,7,&r) && r.consumed==32 && !r.produced);
    i+=r.consumed;
    do {
        CHECK(dg_bridge_process(q,buffer+2*i,N-i,true,chunk,7,&r));
        CHECK(r.produced && r.produced<=7 && j+r.produced<=M && i+r.consumed<=N);
        CHECK(dg_patch_process(dst,r.produced,&(dg_feed){rx,chunk},1,&(dg_tap){out,y+2*j},1));
        i+=r.consumed;
        j+=r.produced;
    } while (!r.finished);
    CHECK(i==N && j==M && dg_runtime_position(dst)==M);
    for (int k=0;k<2;++k) {
        double mono[N],ref[M];
        for (int t=0;t<N;++t) mono[t]=x[2*t+k];
        dg_bridge *single=dg_bridge_create(2,1,0,2,0);
        CHECK(dg_bridge_process(single,mono,N,true,ref,M,&r) && r.finished && r.produced==M);
        for (int t=0;t<M;++t) CHECK(ref[t]==y[2*t+k]);
        dg_bridge_destroy(single);
    }
    dg_runtime_destroy(src);
    dg_runtime_destroy(dst);
    dg_bridge_destroy(q);
    dg_plan_destroy(pa);
    dg_plan_destroy(pb);
}

int main(void) {
    cycles();
    feedback(1,false);
    feedback(7,false);
    feedback(7,true);
    crossing();
    invalid();
    stereo();
    compare(0,0);
    compare(37.5,220e-12);
    return 0;
}
