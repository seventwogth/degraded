#include "degraded/pal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

enum { H=DG_PAL_H, F=DG_PAL_FIELD, N=8*F };
typedef struct { unsigned offset, seen[8]; } capture;
static double raw[N],white[DG_PAL_RGB];

static bool check_line(void *context,const dg_pal_line *l) {
    capture *c=context;
    if (!l->field) return true;
    unsigned n=(unsigned)l->start+c->offset, f=n/F;
    CHECK(f<8 && l->field==f+1 && n%H==0);
    CHECK(l->origin+c->offset==f*F && l->number==1+n/H%625);
    CHECK(fabs(sin((l->phase_rad-f*2.356194490192345)/2))<1e-8);
    int row=dg_pal625_row(n/H);
    if (row>=0) {
        CHECK((unsigned)row==2*c->seen[f]+f%2);
        ++c->seen[f];
        CHECK(l->rgb[300]==(row==0 ? 0 : 255));
        CHECK(l->rgb[3000]==(row==575 ? 0 : 255));
    }
    return true;
}

int main(void) {
    for (int i=0;i<DG_PAL_RGB;i++) white[i]=1;
    dg_pal_encoder *tx=dg_pal_encoder_create();
    dg_pal_receiver *rx=dg_pal_receiver_create(0);
    CHECK(tx && rx);
    for (int i=0;i<DG_PAL_CYCLE;i++) dg_pal625_encode(tx,i,white,raw+i*H);
    double repeat[H];
    dg_pal625_encode(tx,DG_PAL_CYCLE,NULL,repeat);
    CHECK(!memcmp(raw,repeat,sizeof repeat));
    dg_pal_encoder_destroy(tx);
    for (int f=0;f<8;f++) {
        for (int k=-5;k<10;k++) {
            int start=(N+f*F+k*768)%N;
            int width=(k>=0 && k<5) ? 655 : 56;
            for (int j=0;j<768;j++) CHECK(raw[start+j]==(j<width ? -.3 : 0));
        }
    }
    unsigned offsets[]={0,1733,2*F-110,5*F+H};
    for (unsigned i=0;i<4;i++) {
        dg_pal_receiver_reset(rx);
        capture c={.offset=offsets[i]};
        for (unsigned pos=c.offset;pos<N;) {
            unsigned size=i==0 ? 1 : 4093;
            if (size>N-pos) size=N-pos;
            CHECK(dg_pal_decode(rx,raw+pos,raw+pos,size,check_line,&c));
            pos+=size;
        }
        for (unsigned f=0;f<8;f++) CHECK(c.seen[f]==(f*F>=c.offset ? 288u : 0u));
    }
    // Break one broad pulse. Do not predict that field from the previous one.
    dg_pal_receiver_reset(rx);
    memset(raw+F+768,0,655*sizeof(double));
    capture c={0};
    CHECK(dg_pal_decode(rx,raw,raw,3*F,check_line,&c));
    CHECK(c.seen[0]==288 && !c.seen[1] && c.seen[2]==288);
    dg_pal_receiver_destroy(rx);
    return 0;
}
