#include "degraded/vhs.h"
#include "degraded/pal.h"

// Six consecutive low samples reject narrow notches. A separate release
// threshold and dwell suppress chatter near the noise floor. Count only
// observed RF ticks. Saturate the counter even during an indefinite loss.
dg_rf_state dg_rf_step(dg_rf_detector *d,double magnitude) {
    enum { ATTACK=6, RELEASE=6, LONG=DG_PAL_H };
    if (d->state==DG_RF_OK) {
        if (magnitude<.20) {
            if (++d->low==ATTACK) d->state=DG_RF_DROP;
        } else d->low=0;
    } else if (magnitude>=.30) {
        if (++d->high==RELEASE) *d=(dg_rf_detector){0};
    } else {
        d->high=0;
        if (d->low<LONG && ++d->low==LONG) d->state=DG_RF_LOSS;
    }
    return d->state;
}
