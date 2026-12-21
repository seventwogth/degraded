#include "degraded/pal.h"
#include "degraded/vhs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

enum { COUNT=DG_PAL_FIELD*2 };
static double input[COUNT],first[COUNT],again[COUNT];

typedef struct { int delta; unsigned lines; } result;

static bool measure(void *context,const dg_vhs_trace *line) {
    result *r=context;
    CHECK(line->track==r->lines/288);
    CHECK(!line->comb_samples && !line->chroma_in && !line->chroma_out);
    ++r->lines;
    int other=(int)line->track+r->delta;
    if (r->delta && other>=0 && other<2) {
        CHECK(line->side_delta==r->delta && line->side_overlap>0 && line->side_rf>0);
        CHECK(line->main_rf==0 && line->mixed_rf==line->side_rf);
    } else {
        CHECK(!line->side_delta && !line->side_overlap && !line->side_rf && !line->side_chroma);
        CHECK(line->main_rf==line->mixed_rf);
    }
    return true;
}

static bool check_comb(void *context,const dg_vhs_trace *line) {
    unsigned i=(*(unsigned *)context)++;
    CHECK(isfinite(line->chroma_in) && isfinite(line->chroma_out));
    if (i%288<2 || i==287 || i>=574) {
        // New field or no PAL reference at its end.
        CHECK(!line->comb_samples && line->chroma_in==line->chroma_out);
    } else {
        // The first active line (23) is missing its left half.
        CHECK(line->comb_samples==(i==2 ? DG_PAL_WIDTH-DG_PAL_H/2 : DG_PAL_WIDTH));
        CHECK(line->chroma_in>0 && line->chroma_out>0);
    }
    return true;
}

static bool interrupt(void *context,const dg_vhs_trace *line) {
    (void)context;
    (void)line;
    return false;
}

int main(void) {
    dg_pal_encoder *e=dg_pal_encoder_create();
    CHECK(e);
    double rgb[DG_PAL_RGB];
    for (int j=0;j<DG_PAL_RGB;++j) rgb[j]=j%3 ? .15 : .85;
    for (int i=0;i<625;++i) dg_pal625_encode(e,i,rgb,input+i*DG_PAL_H);
    dg_pal_encoder_destroy(e);
    dg_vhs_options o={.profile=DG_VHS_SP,.player_seed=7,.tape_seed=33};
    CHECK(!dg_vhs_record(NULL,COUNT,&o) && !dg_vhs_record(input,SIZE_MAX,&o));
    CHECK(!dg_vhs_record(input,10,&o) && !dg_vhs_record(input,COUNT,NULL));
    CHECK(!dg_vhs_count(NULL) && !dg_vhs_load(NULL) && !dg_vhs_save(NULL,NULL));
    dg_vhs_tape *t=dg_vhs_record(input,COUNT,&o);
    CHECK(t && dg_vhs_count(t)==COUNT);
    CHECK(!dg_vhs_replay(t,first,COUNT-1,&o,NULL,NULL));
    CHECK(!dg_vhs_replay(t,NULL,COUNT,&o,NULL,NULL));
    result r={0};
    CHECK(dg_vhs_play(input,first,COUNT,&o,measure,&r) && r.lines==576);
    memset(input,0,sizeof input);
    // No material setting supplied by the deck may change the stored recording.
    o.tape_seed=55;
    o.scar=(dg_vhs_scar){48,5,1};
    o.custom_dropouts=true;
    o.dropouts=10;
    CHECK(!dg_vhs_replay(t,again,COUNT,&o,interrupt,NULL));
    for (int sign=-1;sign<=1;sign+=2) {
        r=(result){.delta=sign};
        o.tracking_um=sign*49;
        CHECK(dg_vhs_replay(t,again,COUNT,&o,measure,&r) && r.lines==576);
        CHECK(memcmp(again,first,sizeof first));
    }
    o.tracking_um=0;
    CHECK(dg_vhs_replay(t,again,COUNT,&o,NULL,NULL));
    CHECK(!memcmp(again,first,sizeof first));
    unsigned lines=0;
    o.chroma_2h=true;
    CHECK(dg_vhs_replay(t,again,COUNT,&o,check_comb,&lines) && lines==576);
    CHECK(memcmp(again,first,sizeof first));
    for (int field=0;field<2;++field) {
        int start=field*DG_PAL_FIELD;
        int until=24*DG_PAL_H+field*DG_PAL_H/2+252;
        CHECK(!memcmp(again+start,first+start,until*sizeof(double)));
    }
    o.chroma_2h=false;
    CHECK(dg_vhs_replay(t,again,COUNT,&o,NULL,NULL));
    CHECK(!memcmp(again,first,sizeof first));
    CHECK(!dg_vhs_erase(t,0,0,1) && !dg_vhs_erase(t,SIZE_MAX,1,1));
    CHECK(!dg_vhs_erase(t,1,COUNT,1) && !dg_vhs_erase(t,0,COUNT,NAN));
    CHECK(!dg_vhs_overwrite(t,0,NULL,0,COUNT,1));
    CHECK(!dg_vhs_overwrite(t,0,t,1,COUNT-1,1));
    CHECK(!dg_vhs_overwrite(t,0,t,0,SIZE_MAX,1));
    CHECK(dg_vhs_erase(t,0,COUNT,0));
    CHECK(dg_vhs_replay(t,again,COUNT,&o,NULL,NULL));
    CHECK(!memcmp(again,first,sizeof first));
    CHECK(dg_vhs_erase(t,0,COUNT,1));
    CHECK(dg_vhs_replay(t,again,COUNT,&o,NULL,NULL));
    CHECK(memcmp(again,first,sizeof first));
    CHECK(dg_vhs_erase(t,0,COUNT,1));
    CHECK(dg_vhs_replay(t,first,COUNT,&o,NULL,NULL));
    CHECK(!memcmp(again,first,sizeof first));
    // A saturated copy of the tape onto itself preserves the current
    // waveform, but now all populations carry it. The same weak erase
    // must therefore attenuate it again, even after an overlapping copy.
    CHECK(dg_vhs_overwrite(t,0,t,0,COUNT,3));
    CHECK(dg_vhs_replay(t,first,COUNT,&o,NULL,NULL));
    CHECK(!memcmp(again,first,sizeof first));
    CHECK(dg_vhs_erase(t,0,COUNT,1));
    CHECK(dg_vhs_replay(t,first,COUNT,&o,NULL,NULL));
    CHECK(memcmp(again,first,sizeof first));
    o.tracking_um=NAN;
    CHECK(!dg_vhs_replay(t,again,COUNT,&o,NULL,NULL));
    dg_vhs_destroy(t);
    dg_vhs_destroy(NULL);
    return 0;
}
