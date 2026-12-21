#include "degraded/tape.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static void test_response(void) {
    dg_tape_head gap={.gap_um=5};
    dg_tape_head az={.width_um=600,.azimuth_deg=atan(5.0/600)*180/acos(-1.0)};
    dg_tape_head all={1,.5,600,.2};
    CHECK(dg_tape_head_response(&all,0)==1);
    CHECK(fabs(dg_tape_head_response(&all,1e-9)-1)<1e-10);
    CHECK(fabs(dg_tape_head_response(&gap,200))<1e-14);
    CHECK(fabs(dg_tape_head_response(&az,200))<1e-14);
    CHECK(dg_tape_head_response(&az,300)<0);
    az.azimuth_deg=-az.azimuth_deg;
    CHECK(fabs(dg_tape_head_response(&az,300)-dg_tape_head_response(&gap,300))<1e-14);
    // Handbook for Sound Engineers, Table 28-2. W/lambda = 250, 6.1 arcmin.
    dg_tape_head book={.width_um=6350,.azimuth_deg=6.1/60};
    CHECK(fabs(20*log10(dg_tape_head_response(&book,1000/25.4))+3)<.04);
    CHECK(isnan(dg_tape_head_response(&gap,-1)));
    CHECK(isnan(dg_tape_head_response(&az,NAN)));
    CHECK(isnan(dg_tape_head_response(NULL,1)));
}

static void test_medium(void) {
    enum { N=4096 };
    double input[N],ideal[N],filtered[N],again[N];
    for (int i=0;i<N;++i) input[i]=1;
    dg_transport drive={.mm_per_s=64};
    dg_tape_defect mark={2,.001,1};
    dg_tape *t=dg_tape_record(65536,input,N,&drive,&mark,1);
    dg_tape_head gap={.spacing_um=1};
    dg_tape_head point={0};
    dg_tape_player *a=dg_tape_player_create_with_head(t,&drive,&point);
    dg_tape_player *b=dg_tape_player_create_with_head(t,&drive,&gap);
    CHECK(a && b);
    gap.spacing_um=0;
    CHECK(dg_tape_read(b,filtered,NULL,N)==N);
    CHECK(!dg_tape_read(b,filtered,NULL,1));
    CHECK(dg_tape_read(a,ideal,NULL,N)==N);
    CHECK(ideal[N/2]==0 && ideal[N/2-1]==1 && ideal[N/2+1]==1);
    // A one-sample defect is integrated by the head with neighbouring tape.
    CHECK(filtered[N/2]>0 && filtered[N/2]<filtered[N/2+1] && filtered[N/2+1]<1);
    for (int i=1;i<100;++i) CHECK(fabs(filtered[N/2-i]-filtered[N/2+i])<1e-12);
    CHECK(dg_tape_seek(b,0));
    for (size_t i=0;i<N;) {
        size_t n=dg_tape_read(b,again+i,NULL,N-i>17 ? 17 : N-i);
        CHECK(n);
        i+=n;
    }
    CHECK(!memcmp(filtered,again,sizeof again));
    dg_tape_trace trace;
    CHECK(dg_tape_seek(b,2) && dg_tape_read(b,again,&trace,1)==1);
    CHECK(again[0]==filtered[N/2] && trace.gain==0 && trace.source_sample==N/2);
    CHECK(dg_tape_seek(a,0) && dg_tape_read(a,again,NULL,N)==N);
    CHECK(!memcmp(again,ideal,sizeof ideal));
    dg_tape_player_destroy(a);
    dg_tape_player_destroy(b);
    dg_tape_destroy(t);
}

static void test_limits(void) {
    dg_transport drive={.mm_per_s=47.625};
    dg_tape_head bad[]={{-1,0,0,0},{0,-1,0,0},{0,0,-1,0},{0,0,1,90},
                        {0,0,1,-90},{NAN,0,1,0},{0,INFINITY,1,0},{0,0,0,1}};
    double sample=.75,out;
    dg_tape *t=dg_tape_record(48000,&sample,1,&drive,NULL,0);
    CHECK(t && !dg_tape_player_create_with_head(t,&drive,NULL));
    for (size_t i=0;i<sizeof bad/sizeof *bad;++i)
        CHECK(!dg_tape_player_create_with_head(t,&drive,bad+i));
    dg_tape_head head={1,.5,600,-.2};
    dg_tape_player *p=dg_tape_player_create_with_head(t,&drive,&head);
    CHECK(p && dg_tape_read(p,&out,NULL,1)==1 && out==sample);
    dg_tape_player_destroy(p);
    dg_tape_destroy(t);
}

int main(void) {
    test_response();
    test_medium();
    test_limits();
    return 0;
}
