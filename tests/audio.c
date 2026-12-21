#include "degraded/audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#condition); exit(EXIT_FAILURE); \
} } while (0)

enum { N=8192, RATE=48000 };

static void check_blocks(dg_audio_settings settings) {
    double a[N],b[N];
    for (int i=0;i<N;++i) a[i]=b[i]=(i<N/2 ? .001 : .16)*sin(i*.9);
    dg_audio *s=dg_audio_create(RATE,&settings);
    CHECK(s && dg_audio_process(s,a,N));
    dg_audio_reset(s);
    CHECK(dg_audio_process(s,NULL,0));
    for (size_t i=0;i<N;i+=31) CHECK(dg_audio_process(s,b+i,N-i<31 ? N-i : 31));
    CHECK(!memcmp(a,b,sizeof a));
    dg_audio_destroy(s);
}

static void check_pair(void) {
    dg_audio *enc=dg_audio_create(RATE,&(dg_audio_settings){.nr=DG_NR_ENCODE});
    dg_audio *dec=dg_audio_create(RATE,&(dg_audio_settings){.nr=DG_NR_DECODE});
    double x[N],samples[N];
    for (int i=0;i<N;++i) x[i]=samples[i]=i<300 ? 0 : .2*sin(i*.054)*cos(i*.72);
    CHECK(enc && dec && dg_audio_process(enc,samples,N));
    CHECK(samples[300]==x[300]/.1);
    CHECK(dg_audio_process(dec,samples,301));
    CHECK(dg_audio_process(dec,samples+301,N-301));
    for (int i=0;i<N;++i) CHECK(fabs(samples[i]-x[i])<1e-15);
    dg_audio_destroy(enc);
    dg_audio_destroy(dec);
}

static void check_induction(void) {
    for (int i=DG_EMF;i<=DG_EQ_120;++i) {
        dg_audio *s=dg_audio_create(RATE,&(dg_audio_settings){.readout=i});
        double step[]={2,2,3,3};
        CHECK(s && dg_audio_process(s,step,4));
        CHECK(step[0]==0 && step[1]==0);
        if (i==DG_EMF) CHECK(step[2]==-.00318*RATE && step[3]==0);
        else CHECK(step[2]>0 && step[3]>0);
        dg_audio_destroy(s);
    }
}

int main(void) {
    check_blocks((dg_audio_settings){.nr=DG_NR_ENCODE});
    check_blocks((dg_audio_settings){DG_EQ_70,72,.001,DG_NR_DECODE});
    check_blocks((dg_audio_settings){DG_EQ_120,0,.0001,DG_NR_FILTER});
    check_blocks((dg_audio_settings){.readout=DG_EMF});
    check_pair();
    check_induction();
    CHECK(!dg_audio_create(RATE,NULL));
    CHECK(!dg_audio_create(0,&(dg_audio_settings){0}));
    CHECK(!dg_audio_create(RATE,&(dg_audio_settings){.noise_peak=NAN}));
    CHECK(!dg_audio_create(RATE,&(dg_audio_settings){.nr=DG_NR_ENCODE,.readout=DG_EQ_70}));
    CHECK(!dg_audio_create(RATE,&(dg_audio_settings){.readout=42}));
    CHECK(!dg_audio_create(RATE,&(dg_audio_settings){.nr=42}));
    double bad=NAN;
    dg_audio *s=dg_audio_create(RATE,&(dg_audio_settings){0});
    CHECK(s && !dg_audio_process(s,NULL,1) && !dg_audio_process(s,&bad,1));
    dg_audio_destroy(s);
    return 0;
}
