// Standalone reference for the isolated clipper in Bernardo et al. (DAFx25),
// Eq. 3 and Sec. 5.1. Both sample files contain volts, relative to ground.
#include "samples.h"

#include <math.h>
#include <stdlib.h>

static bool clip(double *audio,size_t count,double rate) {
    const double r=2200, c=10e-9, b=2*r*2.52e-9, q=1.752*.02586;
    const double g=2*r*c*rate;
    double history=0;
    for (size_t i=0;i<count;i++) {
        if (fabs(audio[i])>5) return false;
        // Trapezoidal rule. Solve (1+g)v + b*sinh(v/q) = u + history.
        // On the positive half-axis both separate inverses bound the
        // solution from above. Newton descends from the tighter bound.
        double rhs=audio[i]+history, y=fabs(rhs);
        double v=fmin(y/(1+g),q*asinh(y/b));
        for (unsigned j=0;;j++) {
            double f=(1+g)*v+b*sinh(v/q)-y;
            if (fabs(f)<1e-11) break;
            if (j==24) return false;
            v-=f/(1+g+b/q*cosh(v/q));
        }
        audio[i]=copysign(v,rhs);
        history=2*g*audio[i]-history;
    }
    return true;
}

int main(int argc,char **argv) {
    char *end=NULL;
    double rate=argc==4 ? strtod(argv[1],&end) : 0;
    if (!(rate>=48000 && rate<=2000000) || *end) {
        fprintf(stderr,"diode_study RATE_HZ INPUT.f32 OUTPUT.f32\n");
        return 2;
    }
    size_t count;
    double *audio=read_signal(argv[2],&count);
    if (!audio) return 1;
    bool ok=clip(audio,count,rate);
    if (!ok) fprintf(stderr,"Check input (±5 V) and clipper convergence\n");
    if (ok) ok=write_signal(argv[3],audio,count);
    free(audio);
    return ok ? 0 : 1;
}
