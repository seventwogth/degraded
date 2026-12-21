#include "degraded/audio.h"

#include <math.h>
#include <stdlib.h>

struct dg_audio {
    dg_audio_settings settings;
    double fs,detector,split,b0,b1,feedback;
    uint32_t rng;
    double flux,emf,eq,power,low,filtered;
    bool started;
};

static const double turn=6.283185307179586;
static const double tau=.00318;

void dg_audio_reset(dg_audio *s) {
    if (!s) return;
    s->rng=s->settings.noise_seed;
    s->flux=s->emf=s->eq=s->power=s->low=s->filtered=0;
    s->started=false;
}

dg_audio *dg_audio_create(uint32_t rate,const dg_audio_settings *o) {
    if (!rate || !o || o->readout<DG_FLUX || o->readout>DG_EQ_120 ||
        o->nr<DG_NR_OFF || o->nr>DG_NR_FILTER ||
        !(o->noise_peak>=0) || !isfinite(o->noise_peak) ||
        (o->nr==DG_NR_ENCODE && (o->readout!=DG_FLUX || o->noise_peak))) return NULL;
    dg_audio *s=malloc(sizeof(*s));
    if (!s) return NULL;
    s->fs=rate;
    s->settings=*o;
    // Bilinear transform of -(1 + s*t_high)/(1 + s*tau).
    double k=2*s->fs,high=o->readout==DG_EQ_70 ? .000070 : .000120;
    s->b0=-(1+k*high)/(1+k*tau);
    s->b1=-(1-k*high)/(1+k*tau);
    s->feedback=(k*tau-1)/(1+k*tau);
    s->detector=-expm1(-1/(.020*s->fs));
    s->split=-expm1(-turn*3000/s->fs);
    dg_audio_reset(s);
    return s;
}

void dg_audio_destroy(dg_audio *s) { free(s); }

static double readout(dg_audio *s,double x) {
    if (s->settings.readout==DG_FLUX) return x;
    // Assume constant flux before the first sample, including at a seek.
    double emf=s->started ? -tau*s->fs*(x-s->flux) : 0;
    s->flux=x;
    s->started=true;
    if (s->settings.readout==DG_EMF) return emf;
    s->eq=s->b0*emf+s->b1*s->emf+s->feedback*s->eq;
    s->emf=emf;
    return s->eq;
}

static double compand(dg_audio *s,double x) {
    // Both halves use the *previous* encoded RMS. The decoder can therefore
    // reproduce the encoder's gain exactly on an undisturbed channel.
    double gain=fmin(1,fmax(.1,sqrt(s->power)/.25));
    bool encode=s->settings.nr==DG_NR_ENCODE;
    double encoded=encode ? x/gain : x;
    s->power+=s->detector*(encoded*encoded-s->power);
    return encode ? encoded : encoded*gain;
}

static double dynamic_filter(dg_audio *s,double x) {
    s->low+=s->split*(x-s->low);
    double high=x-s->low;
    s->power+=s->detector*(high*high-s->power);
    double open=fmin(1,fmax(0,(sqrt(s->power)-.002)/.018));
    double cutoff=1800+16200*open;
    s->filtered+=-expm1(-turn*cutoff/s->fs)*(x-s->filtered);
    return s->filtered;
}

bool dg_audio_process(dg_audio *s,double *samples,size_t count) {
    if (!s || (!samples && count)) return false;
    for (size_t i=0;i<count;++i) {
        if (!isfinite(samples[i])) return false;
        double x=readout(s,samples[i]);
        if (s->settings.noise_peak) {
            s->rng=1664525u*s->rng+1013904223u;
            x+=s->settings.noise_peak*(s->rng*0x1p-31-1);
        }
        switch (s->settings.nr) {
            case DG_NR_ENCODE: case DG_NR_DECODE: x=compand(s,x); break;
            case DG_NR_FILTER: x=dynamic_filter(s,x); break;
            case DG_NR_OFF: break;
        }
        if (!isfinite(x) || !isfinite(s->power)) return false;
        samples[i]=x;
    }
    return true;
}
