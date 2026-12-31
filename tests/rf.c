#include "degraded/pal.h"
#include "degraded/vhs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

static double noise(uint32_t *seed) {
    *seed=1664525u*(*seed)+1013904223u;
    return .02*(*seed*0x1p-31-1);
}

static void clean(void) {
    dg_rf_detector d={0};
    uint32_t seed=33;
    unsigned false_events=0;
    // Ten seconds of continuously observed RF. Repeat a slow triangular
    // gain ramp, including a level typical of head switching in SP.
    for (unsigned i=0;i<10u*DG_PAL_RATE;++i) {
        double magnitude=.4+.6*fabs((i%65536)*0x1p-15-1)+noise(&seed);
        dg_rf_state prev=d.state;
        if (dg_rf_step(&d,magnitude)!=DG_RF_OK && prev==DG_RF_OK) ++false_events;
    }
    printf("Clean RF: %u false events in 10 s\n",false_events);
    CHECK(false_events<=1);
}

static void isolated(void) {
    uint32_t seed=2026;
    enum { CASES=360, N=512 };
    unsigned hits=0,extra=0,worst=0;
    dg_rf_detector d={0};
    for (unsigned k=0;k<CASES;++k) {
        unsigned start=24+(seed>>24)%127, end=start+(48u<<(k%3));
        double gain=.6+.4*(k%5)/4;
        double ratio=(double[]){.1,.03162277660168379,.01}[(k/3)%3];
        bool found=false;
        for (unsigned j=0;j<N;++j) {
            bool inside=j>=start && j<end;
            double rf=gain*(inside ? ratio : 1)+noise(&seed);
            dg_rf_state prev=d.state;
            dg_rf_state state=dg_rf_step(&d,fabs(rf));
            CHECK(state!=DG_RF_LOSS);
            if (prev==DG_RF_OK && state==DG_RF_DROP) {
                if (inside && !found) {
                    found=true;
                    ++hits;
                    if (j-start>worst) worst=j-start;
                } else ++extra;
            }
            if (j==end+5) CHECK(state==DG_RF_OK);
        }
    }
    printf("Isolated: %u/%d, extra %u, max assertion delay %u ticks\n",hits,CASES,extra,worst);
    CHECK(hits*100>=95*CASES && !extra && worst==5);
}

static void thresholds(void) {
    dg_rf_detector d={0};
    for (int i=0;i<5;++i) CHECK(dg_rf_step(&d,.19)==DG_RF_OK);
    CHECK(dg_rf_step(&d,.20)==DG_RF_OK);
    for (int i=0;i<5;++i) CHECK(dg_rf_step(&d,.19)==DG_RF_OK);
    CHECK(dg_rf_step(&d,.19)==DG_RF_DROP);
    for (int i=6;i<DG_PAL_H-1;++i) CHECK(dg_rf_step(&d,.25)==DG_RF_DROP);
    CHECK(dg_rf_step(&d,.25)==DG_RF_LOSS);
    for (int i=0;i<5;++i) CHECK(dg_rf_step(&d,.31)==DG_RF_LOSS);
    CHECK(dg_rf_step(&d,.29)==DG_RF_LOSS);
    for (int i=0;i<5;++i) CHECK(dg_rf_step(&d,.30)==DG_RF_LOSS);
    CHECK(dg_rf_step(&d,.30)==DG_RF_OK);
}

enum { COUNT=2*DG_PAL_FIELD };
static double input[COUNT],output[COUNT];
static dg_vhs_trace rows[576];

static bool collect(void *context,const dg_vhs_trace *t) {
    unsigned *pos=context;
    CHECK(*pos<576 && t->rf_min>=0 && t->rf_rms>=t->rf_min);
    rows[(*pos)++]=*t;
    return true;
}

static void replay(const dg_vhs_tape *t,const dg_vhs_options *o) {
    unsigned pos=0;
    CHECK(dg_vhs_replay(t,output,COUNT,o,collect,&pos) && pos==576);
}

// A local erase changes the actual recorded bands without creating any
// defect labels. Then alter only labels within the erased region.
static void deck(void) {
    dg_pal_encoder *encoder=dg_pal_encoder_create();
    double rgb[DG_PAL_RGB]={0};
    CHECK(encoder);
    for (int i=0;i<625;++i) dg_pal625_encode(encoder,i,rgb,input+i*DG_PAL_H);
    dg_pal_encoder_destroy(encoder);
    dg_vhs_options o={.profile=DG_VHS_SP,.player_seed=7,.detect_rf=true};
    dg_vhs_tape *t=dg_vhs_record(input,COUNT,&o);
    CHECK(t);
    replay(t,&o);
    for (int i=0;i<576;++i) CHECK(!rows[i].rf_events && !rows[i].rf_loss_samples);
    CHECK(dg_vhs_erase(t,rows[80].start+252+240,48,3));
    replay(t,&o);
    CHECK(!rows[80].length && !rows[80].scar_length);
    CHECK(rows[80].rf_events==1 && rows[80].rf_first==245 && rows[80].rf_drop_samples==48);
    static dg_vhs_trace saved[576];
    memcpy(saved,rows,sizeof saved);
    // Place a real tape-map scar entirely inside the demagnetised
    // interval. Both bands are already zero, so the measured RF is
    // identical although the reference labels at the probe differ.
    double step=4850./DG_PAL_RATE,along=(rows[80].start+252+264)*step;
    double sn=.049/(23.39/50);
    o.scar=(dg_vhs_scar){along*sqrt(1-sn*sn),along*sn,12.5*step};
    dg_vhs_tape *marked=dg_vhs_record(input,COUNT,&o);
    CHECK(marked && dg_vhs_erase(marked,rows[80].start+252+240,48,3));
    memcpy(input,output,sizeof input);
    replay(marked,&o);
    CHECK(rows[80].scar_first==252 && rows[80].scar_length==25);
    CHECK(!memcmp(input,output,sizeof input));
    dg_vhs_destroy(marked);
    for (int i=0;i<576;++i) {
        CHECK(rows[i].rf_rms==saved[i].rf_rms && rows[i].rf_min==saved[i].rf_min);
        CHECK(rows[i].rf_first==saved[i].rf_first && rows[i].rf_events==saved[i].rf_events);
        CHECK(rows[i].rf_drop_samples==saved[i].rf_drop_samples);
        CHECK(rows[i].rf_loss_samples==saved[i].rf_loss_samples);
    }
    // Move off track towards the unrecorded side of the last track.
    o.tracking_um=49;
    replay(t,&o);
    unsigned events=0,lost=0;
    for (int i=288;i<576;++i) {
        events+=rows[i].rf_events;
        lost+=rows[i].rf_loss_samples;
    }
    printf("Tracking +49 um, last field: %u events, %u sustained loss samples\n",events,lost);
    CHECK(events==1 && lost>350000);
    dg_vhs_destroy(t);
}

int main(void) {
    thresholds();
    isolated();
    deck();
    clean();
    return 0;
}
