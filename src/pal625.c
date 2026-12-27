#include "pal625.h"

#include <math.h>
#include <string.h>

enum { H=DG_PAL_H, HALF=H/2, ACTIVE=252, W=DG_PAL_WIDTH,
       EQUAL=56, BROAD=655, FIELD_HALVES=625 };
static const double pi=3.141592653589793;

int dg_pal625_row(uint64_t index) {
    int line=(int)(index%625)+1;
    if (line>=23 && line<=310) return 2*(line-23);
    if (line>=336 && line<=623) return 2*(line-336)+1;
    return -1;
}

// Active coordinates, excluding the 1.5 us front and 10.5 us back intervals
// at the half-line edges. The entire blanking interval lasts 25H + 12 us.
void pal625_window(unsigned number,int *left,int *right) {
    *left=number==23 ? HALF : 0;
    *right=number==623 ? W-HALF : W;
}

// BT.1700 B Fig. 8. The tail of this frame belongs to the NEXT mask.
static bool carrier_burst(unsigned i) {
    unsigned line=i%625+1;
    if ((i/625)%2)
        return line>=6 && line<623 && (line<311 || line>319);
    return line>=7 && line<622 && (line<310 || line>318);
}

void dg_pal625_encode(dg_pal_encoder *e,uint64_t index,
                      const double rgb[DG_PAL_RGB],double out[DG_PAL_H]) {
    unsigned i=(unsigned)(index%DG_PAL_CYCLE);
    bool picture=dg_pal625_row(i)>=0;
    dg_pal_encode(e,index,carrier_burst(i),picture ? rgb : NULL,out);
    if (picture) {
        int left,right;
        pal625_window(i%625+1,&left,&right);
        memset(out+ACTIVE,0,left*sizeof(*out));
        memset(out+ACTIVE+right,0,(W-right)*sizeof(*out));
    }
    for (unsigned k=0;k<2;++k) {
        unsigned t=(2*i+k)%FIELD_HALVES;
        if (t>=10 && t<FIELD_HALVES-5) continue;
        int width=t<5 ? BROAD : EQUAL;
        double *p=out+k*HALF;
        for (int j=0;j<HALF;++j) p[j]=j<width ? -0.3 : 0;
    }
}

static bool near_width(uint64_t width,unsigned target) {
    return width>=target-4 && width<=target+4;
}

// Observe the sync branch only. Acquisition requires five broad pulses,
// five short ones and the correct return to H. At a cut the preamble may
// be incomplete. Never extrapolate a field across a missing vertical group.
void pal625_pulse(field_clock *c,uint64_t start,uint64_t width) {
    bool eq=near_width(width,EQUAL), broad=near_width(width,BROAD);
    bool adjacent=start-c->last==HALF;
    c->last=start;
    if (c->aligned && start-c->origin>=DG_PAL_FIELD) c->aligned=false;
    if (c->count==10 && near_width(width,113)) {
        uint64_t dt=start-c->origin;
        c->aligned=dt==10*HALF || dt==11*HALF;
        c->second=dt==11*HALF;
        c->field=0;
        c->count=0;
    } else if (c->count && c->count<10 && adjacent && (c->count<5 ? broad : eq)) {
        ++c->count;
    } else {
        c->count=0;
        if (broad && (start<5*HALF || (adjacent && c->pre==5))) {
            c->origin=start;
            c->aligned=false;
            c->count=1;
        }
    }
    c->pre=eq ? (adjacent ? c->pre+1 : 1) : 0;
}

// Infer the colour field from three observations: H offset, PAL switch,
// and carrier phase. The same burst mask occurs twice per eight fields.
void pal625_label(field_clock *c,dg_pal_line *line,double carrier_rad) {
    line->field=line->number=0;
    line->origin=0;
    line->phase_rad=0;
    if (!c->aligned || line->start<c->origin) return;
    uint64_t dt=line->start-c->origin;
    if (dt>=DG_PAL_FIELD || dt%H!=(c->second ? HALF : 0)) return;
    unsigned number=(c->second ? 314 : 1)+(unsigned)(dt/H);
    pal625_identify(c,line,number,carrier_rad*dt);
}

void pal625_identify(field_clock *c,dg_pal_line *line,unsigned number,double advance) {
    if (!c->field && line->sign) {
        double phase=remainder(line->burst_rad-line->sign*3*pi/4-advance,2*pi);
        int first_sign=(number%2) ? line->sign : -line->sign;
        unsigned f=(first_sign<0 ? 2u : 0u)+(c->second ? 1u : 0u);
        double offset=remainder(phase-f*3*pi/4,2*pi);
        if (offset < -pi/2 || offset >= pi/2) f+=4;
        c->field=f+1;
        c->phase=phase;
    }
    if (!c->field) return;
    line->origin=c->origin;
    line->field=c->field;
    line->number=number;
    line->phase_rad=c->phase;
}

// Holding a single mixed sample across an edge turns the instantaneous
// carrier phase into DC. Repeat a short section instead: 27 samples are
// 4.988 cycles at 4.43361875 MHz. Keep constant extension for baseband.
void pal625_filter(double *restrict row,const double *restrict h,
                   double *restrict scratch,int radius,bool carrier) {
    int period=carrier ? 27 : 1;
    for (int i=0;i<radius;++i) {
        scratch[radius-1-i]=row[period-1-i%period];
        scratch[radius+W+i]=row[W-period+i%period];
    }
    memcpy(scratch+radius,row,W*sizeof(double));
    memset(row,0,W*sizeof(double));
    for (int j=0;j<=2*radius;++j)
        for (int i=0;i<W;++i) row[i]+=scratch[i+j]*h[2*radius-j];
}
