#include "degraded/pal.h"
#include "degraded/signal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

enum { H=DG_PAL_H, ROWS=9, SAMPLES=H*ROWS };
static double raw[SAMPLES],sync_v[SAMPLES];

typedef struct {
    unsigned offset,first,seen;
} capture;

static bool verify(void *context,const dg_pal_line *line) {
    capture *c=context;
    unsigned row=c->first+c->seen++;
    CHECK(row<ROWS);
    CHECK(line->start==row*H-c->offset);
    bool missing=(row==4 || row==5);
    CHECK(fabs(line->burst_v-(missing ? 0 : 0.15))<1e-12);
    dg_pal_state expected=missing ? DG_PAL_NO_BURST :
        (row==c->first || row==6) ? DG_PAL_ACQUIRING : DG_PAL_COLOR;
    CHECK(line->state==expected);
    const uint8_t *pixel=line->rgb+3*500;
    if (expected==DG_PAL_COLOR) {
        CHECK(line->sign==(row%2 ? -1 : 1));
        CHECK(pixel[0]>=253 && pixel[1]<=2 && pixel[2]<=2);
    } else {
        CHECK(line->sign==0);
        CHECK(pixel[0]==pixel[1] && pixel[1]==pixel[2]);
    }
    return true;
}

static bool stop(void *context,const dg_pal_line *line) {
    (void)context;
    (void)line;
    return false;
}

int main(void) {
    double rgb[DG_PAL_RGB]={0};
    for (int i=0;i<DG_PAL_WIDTH;i++) rgb[3*i]=1;
    dg_pal_encoder *e=dg_pal_encoder_create();
    CHECK(e);
    for (unsigned i=0;i<ROWS;++i) dg_pal_encode(e,i,i!=4 && i!=5,rgb,raw+i*H);
    CHECK(raw[0]==-0.3 && raw[112]==-0.3 && raw[113]==0 && raw[1500]==0);
    double repeat[H];
    dg_pal_encode(e,2500,true,rgb,repeat);
    CHECK(!memcmp(raw,repeat,sizeof repeat));
    dg_pal_encoder_destroy(e);

    dg_graph *g=dg_graph_create(DG_PAL_RATE);
    dg_probe p={dg_lowpass_rc(g,DG_INPUT,620,510e-12),sync_v};
    CHECK(dg_render(g,raw,SAMPLES,&p,1));
    CHECK(!dg_pal_receiver_create(36));
    dg_pal_receiver *r=dg_pal_receiver_create(5);
    CHECK(r);
    CHECK(dg_pal_decode(r,NULL,NULL,0,verify,NULL));
    CHECK(!dg_pal_decode(r,raw,NULL,1,verify,NULL));
    CHECK(!dg_pal_decode(r,raw,sync_v,SAMPLES,stop,NULL));
    unsigned offsets[]={0,1,113,1528,1536,1733};
    for (size_t i=0;i<sizeof offsets/sizeof offsets[0];++i) {
        unsigned offset=offsets[i];
        dg_pal_receiver_reset(r);
        dg_graph_reset(g);
        CHECK(dg_render(g,raw+offset,SAMPLES-offset,&p,1));
        capture c={.offset=offset,.first=(offset+H-1)/H};
        for (unsigned pos=0;pos<SAMPLES-offset;) {
            unsigned step=i ? 257 : 1;
            unsigned remain=SAMPLES-offset-pos;
            if (step>remain) step=remain;
            CHECK(dg_pal_decode(r,raw+offset+pos,sync_v+pos,step,verify,&c));
            pos+=step;
        }
        CHECK(c.seen==ROWS-c.first);
    }
    dg_pal_receiver_reset(r);
    CHECK(dg_pal_decode(r,raw,raw,H/2,stop,NULL)); // partial line emits nothing
    dg_pal_receiver_destroy(r);
    dg_graph_destroy(g);
    puts("PAL tests passed");
    return 0;
}
