#include "degraded/tape.h"
#include "degraded/magnetic.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

static const dg_transport normal={.mm_per_s=47.625};

static void test_speed(void) {
    double input[8]={0,1,2,3,4,5,6,7},out[17];
    dg_tape_trace trace[17];
    dg_transport fast={.mm_per_s=2*normal.mm_per_s};
    dg_tape *t=dg_tape_record(8,input,8,&fast,NULL,0);
    CHECK(t && dg_tape_length_mm(t)==95.25);
    dg_tape_player *p=dg_tape_player_create(t,&normal);
    CHECK(p && dg_tape_read(p,out,trace,17)==16);
    for (int i=0;i<16;++i) {
        CHECK(trace[i].source_sample==i*.5 && trace[i].gain==1);
        CHECK(fabs(out[i]-fmin(7,i*.5))<1e-12);
    }
    CHECK(dg_tape_read(p,out,NULL,1)==0);
    dg_tape_player_destroy(p);
    dg_tape_destroy(t);

    t=dg_tape_record(8,input,8,&normal,NULL,0);
    p=dg_tape_player_create(t,&fast);
    CHECK(p && dg_tape_read(p,out,NULL,17)==4);
    for (int i=0;i<4;++i) CHECK(out[i]==2*i);
    dg_tape_player_destroy(p);
    dg_tape_destroy(t);
}

static void test_motion(void) {
    enum { N=4096 };
    double input[N],out[N],again[N];
    for (int i=0;i<N;++i) input[i]=sin(.3*i);
    dg_transport motor={47.625,{.01,.8,.4},{.003,20,-.25}};
    dg_tape *t=dg_tape_record(N,input,N,&motor,NULL,0);
    dg_tape_player *a=dg_tape_player_create(t,&motor);
    dg_tape_player *b=dg_tape_player_create(t,&normal);
    CHECK(a && b);
    // One second contains exactly twenty flutter cycles but only part of one wow cycle.
    double omega=2*acos(-1.0)*motor.wow.hz;
    double extra=motor.wow.peak*(cos(.4)-cos(omega+.4))/omega;
    CHECK(fabs(dg_tape_length_mm(t)-motor.mm_per_s*(1+extra))<1e-12);
    // Matching speeds and phases cancel even when the motor is uneven.
    CHECK(dg_tape_read(a,out,NULL,N)==N && !memcmp(input,out,sizeof input));
    CHECK(!dg_tape_read(a,out,NULL,1));
    CHECK(dg_tape_read(b,out,NULL,N)==N && memcmp(input,out,sizeof input));
    CHECK(dg_tape_seek(b,0));
    for (size_t i=0;i<N;) {
        size_t n=N-i<31 ? N-i : 31;
        CHECK(dg_tape_read(b,again+i,NULL,n)==n);
        i+=n;
    }
    CHECK(!memcmp(out,again,sizeof out));
    CHECK(dg_tape_seek(a,0) && dg_tape_read(a,out,NULL,N)==N);
    CHECK(!memcmp(input,out,sizeof input));
    dg_tape_player_destroy(b);
    dg_tape_player_destroy(a);
    dg_tape_destroy(t);
}

static void test_dropout(void) {
    double input[128],out[128],again[128],fast[64];
    for (int i=0;i<128;++i) input[i]=1;
    dg_transport drive={.mm_per_s=64};
    dg_tape_defect marks[]={{32,8,1},{48,4,.5},{48,8,.5}};
    dg_tape *t=dg_tape_record(128,input,128,&drive,marks,3);
    dg_tape_player *a=dg_tape_player_create(t,&drive);
    drive.mm_per_s=128;
    dg_tape_player *b=dg_tape_player_create(t,&drive);
    CHECK(a && b);
    marks[0].depth=0;
    input[0]=0;
    dg_tape_trace trace[128];
    CHECK(dg_tape_read(a,out,trace,128)==128);
    CHECK(out[0]==1 && out[56]==1 && out[64]==0 && out[72]==1);
    CHECK(trace[64].position_mm==32 && trace[64].gain==0 && out[96]==.25);
    CHECK(dg_tape_seek(a,0));
    CHECK(dg_tape_read(a,again,NULL,53)==53);
    CHECK(!dg_tape_seek(a,NAN) && !dg_tape_seek(a,-1) && !dg_tape_seek(a,65));
    CHECK(dg_tape_read(b,fast,trace,64)==64 && trace[32].position_mm==32);
    CHECK(dg_tape_read(a,again+53,NULL,75)==75);
    CHECK(!memcmp(out,again,sizeof out));
    for (int i=0;i<64;++i) CHECK(fast[i]==again[2*i]);
    CHECK(dg_tape_seek(b,30));
    CHECK(dg_tape_read(b,out,trace,3)==3 && fabs(out[0]-.5)<1e-14 && out[2]==0);
    CHECK(trace[2].source_sample==64 && trace[2].gain==0);
    CHECK(dg_tape_seek(b,64) && !dg_tape_read(b,out,NULL,1));
    dg_tape_player_destroy(b);
    dg_tape_player_destroy(a);
    dg_tape_destroy(t);
}

static void test_edits(void) {
    double src[]={1,-1,1,-1,1},bad[]={.4,NAN},over[]={.25,.5},out[5];
    dg_transport drive={.mm_per_s=5};
    dg_tape *t=dg_tape_blank(5,5,&drive,NULL,0);
    CHECK(t && dg_tape_count(t)==5 && dg_tape_rate(t)==5);
    CHECK(dg_tape_write(t,0,src,5,2,1,12));
    CHECK(!dg_tape_write(t,0,bad,2,4,1,4));
    CHECK(!dg_tape_write(t,4,over,2,1,0,1));
    CHECK(!dg_tape_write(t,NAN,over,2,1,0,1));
    CHECK(!dg_tape_erase(t,0,6,3,16) && !dg_tape_erase(t,2.1,2.6,3,16));
    CHECK(!dg_tape_erase(t,1,2,3,0) && !dg_tape_erase(t,0,5,NAN,4));
    CHECK(dg_tape_erase(t,.2,3,1.3,16));
    CHECK(dg_tape_write(t,2,over,2,1,.7,8));
    dg_tape_player *p=dg_tape_player_create(t,&drive);
    CHECK(p && dg_tape_read(p,out,NULL,5)==5);
    for (int i=0;i<5;++i) {
        dg_magnetic_cell cell={0};
        dg_magnetic_expose(&cell,2*src[i],1,12);
        if (i==1 || i==2) dg_magnetic_expose(&cell,0,1.3,16);
        if (i==2 || i==3) dg_magnetic_expose(&cell,over[i-2],.7,8);
        CHECK(out[i]==dg_magnetic_level(&cell));
    }
    dg_tape_player_destroy(p);
    CHECK(dg_tape_add_noise(t,0,.01) && !dg_tape_add_noise(t,0,.02));
    dg_tape_destroy(t);
    t=dg_tape_record(5,src,5,&drive,NULL,0);
    CHECK(t && !dg_tape_write(t,0,over,2,1,.7,8) && !dg_tape_erase(t,0,5,2,8));
    dg_tape_destroy(t);
}

static void test_limits(void) {
    double sample=1,out;
    dg_transport bad[]={ {0}, {.mm_per_s=INFINITY}, {1,{.5,1,0},{.5,3,0}},
                         {1,{.5,0,0},{0,0,0}}, {1,{0,0,0},{.1,24000,0}}, {1,{0,0,0},{0,0,NAN}} };
    dg_tape_defect marks[]={ {0,0,.5},{0,1,2},{1,1,.5},{NAN,1,.2} };
    dg_tape *t=dg_tape_record(48000,&sample,1,&normal,NULL,0);
    CHECK(t);
    for (size_t i=0;i<sizeof bad/sizeof *bad;++i) {
        CHECK(!dg_tape_record(48000,&sample,1,&bad[i],NULL,0));
        CHECK(!dg_tape_player_create(t,&bad[i]));
    }
    for (size_t i=0;i<sizeof marks/sizeof *marks;++i)
        CHECK(!dg_tape_record(48000,&sample,1,&normal,&marks[i],1));
    CHECK(!dg_tape_record(0,&sample,1,&normal,NULL,0));
    CHECK(!dg_tape_record(48000,&sample,0,&normal,NULL,0));
    CHECK(!dg_tape_record(48000,&sample,SIZE_MAX,&normal,NULL,0));
    CHECK(!dg_tape_record(48000,&sample,1,&normal,NULL,1));
    sample=NAN;
    CHECK(!dg_tape_record(48000,&sample,1,&normal,NULL,0));
    dg_tape_player *p=dg_tape_player_create(t,&normal);
    CHECK(p && !dg_tape_read(p,NULL,NULL,1) && !dg_tape_read(p,&out,NULL,0));
    CHECK(dg_tape_read(p,&out,NULL,1)==1 && out==1 && !dg_tape_read(p,&out,NULL,1));
    dg_tape_player_destroy(p);
    dg_tape_destroy(t);
}

int main(void) {
    test_speed();
    test_motion();
    test_dropout();
    test_edits();
    test_limits();
    return 0;
}
