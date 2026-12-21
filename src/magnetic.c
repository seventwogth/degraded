#include "degraded/magnetic.h"

#include <math.h>

// Normalised Preisach distribution. Each group has one coercive half-width
// c and a continuum of relay centres b in [-spread, spread]. The relay at b
// switches up at b+c and down at b-c. All centres below q are up.
// Midpoints and density are illustrative, not fitted to a tape formulation.
static const double spread=.8;

static void advance(dg_magnetic_cell *cell,double field) {
    for (int i=0;i<DG_MAGNETIC_GROUPS;++i) {
        double c=.2+1.6*(i+.5)/DG_MAGNETIC_GROUPS;
        double q=cell->boundary[i];
        if (field-c>q) q=field-c;
        if (field+c<q) q=field+c;
        cell->boundary[i]=q>spread ? spread : q< -spread ? -spread : q;
    }
}

double dg_magnetic_level(const dg_magnetic_cell *cell) {
    if (!cell) return NAN;
    double sum=0;
    for (int i=0;i<DG_MAGNETIC_GROUPS;++i) {
        // Integral of 3/4 (1-z^2) on [-1,1], converted to signed moment.
        double z=cell->boundary[i]/spread;
        sum+=z*(1.5-.5*z*z);
    }
    return sum/DG_MAGNETIC_GROUPS;
}

double dg_magnetic_step(dg_magnetic_cell *cell,double field) {
    if (!cell || !isfinite(field)) return NAN;
    advance(cell,field);
    return dg_magnetic_level(cell);
}

double dg_magnetic_expose(dg_magnetic_cell *cell,double audio,double peak,unsigned cycles) {
    if (!cell || !cycles || !(peak>=0) || !isfinite(fabs(audio)+peak)) return NAN;
    // Rate-independent relays only need the turning points. There is no
    // high-frequency sine sampled on the audio clock.
    if (peak==0) advance(cell,audio);
    else {
        for (unsigned i=0;i<cycles;++i) {
            advance(cell,(audio+peak)*(1-(double)i/cycles));
            advance(cell,(audio-peak)*(1-(i+.5)/cycles));
        }
    }
    return dg_magnetic_step(cell,0);
}
