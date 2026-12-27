#include "timebase.h"

#include <math.h>

static uint64_t gcd(uint64_t a,uint64_t b) {
    while (b) {
        uint64_t r=a%b;
        a=b;
        b=r;
    }
    return a;
}

static bool scale(uint64_t *value,double ppm) {
    if (!*value || !isfinite(ppm) || fabs(ppm)>2000) return false;
    uint64_t factor=INT64_C(1000000000000)+llround(ppm*1e6);
    if (*value>UINT64_MAX/factor) return false;
    *value*=factor;
    return true;
}

bool dg_clock_init(dg_clock *clock,uint64_t num,uint64_t den,double local_ppm,double event_ppm) {
    if (!scale(&num,local_ppm) || !scale(&den,event_ppm)) return false;
    uint64_t divisor=gcd(num,den);
    num/=divisor;
    den/=divisor;
    *clock=(dg_clock){.denominator=den,.step={num/den,num%den}};
    return true;
}

static bool add(dg_stamp *a,dg_stamp b,uint64_t den) {
    uint64_t gap=den-b.remainder;
    bool carry=a->remainder>=gap;
    if (b.tick>UINT64_MAX-a->tick || (carry && b.tick==UINT64_MAX-a->tick)) return false;
    a->tick+=b.tick+carry;
    a->remainder=carry ? a->remainder-gap : a->remainder+b.remainder;
    return true;
}

bool dg_clock_advance(dg_clock *clock,uint64_t events) {
    if (events>UINT64_MAX-clock->event) return false;
    // Binary multiplication of mixed fractions avoids an overflowing
    // events * numerator product, including on compilers without int128.
    dg_stamp next=clock->now,step=clock->step;
    for (uint64_t n=events;n;n>>=1) {
        if ((n&1) && !add(&next,step,clock->denominator)) return false;
        if (n>1 && !add(&step,step,clock->denominator)) return false;
    }
    clock->event+=events;
    clock->now=next;
    return true;
}

bool dg_clock_equal(const dg_clock *a,const dg_clock *b) {
    uint64_t x=gcd(a->now.remainder,a->denominator);
    uint64_t y=gcd(b->now.remainder,b->denominator);
    return a->now.tick==b->now.tick &&
           a->now.remainder/x==b->now.remainder/y && a->denominator/x==b->denominator/y;
}
