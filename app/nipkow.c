#include "degraded/nipkow.h"
#include "samples.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Fixed observation clock, deliberately independent of both motor speeds.
enum { WINDOW=DG_NIPKOW_RATE*80/1000 };

static int usage(void) {
    fprintf(stderr,"degraded_nipkow transmit LIGHT.f32 VOLTS.f32 [--frames N] [options]\n"
                   "degraded_nipkow receive VOLTS.f32 EXPOSURES.f32 [options]\n"
                   "  --rpm 750 --phase 0 --diameter-mm 0.62 --cutoff-hz 12000 --block 7680\n"
                   "224x448 linear light or integrated exposures (s), 96000 Hz mono volts.\n"
                   "Packed float32 LE, new outputs only. One CSV row per 80 ms on stdout.\n");
    return 2;
}

int main(int argc,char **argv) {
    if (argc<4 || argc%2) return usage();
    bool tx=!strcmp(argv[1],"transmit");
    if (!tx && strcmp(argv[1],"receive")) return usage();
    dg_nipkow_config config={750,0,.62,12000};
    size_t frames=1,block=WINDOW;
    for (int i=4;i<argc;i+=2) {
        char *end;
        errno=0;
        double v=strtod(argv[i+1],&end);
        if (errno || end==argv[i+1] || *end || !isfinite(v)) return usage();
        if (!strcmp(argv[i],"--rpm")) config.rpm=v;
        else if (!strcmp(argv[i],"--phase")) config.phase=v;
        else if (!strcmp(argv[i],"--diameter-mm")) config.diameter_mm=v;
        else if (!strcmp(argv[i],"--cutoff-hz")) config.cutoff_hz=v;
        else if (!strcmp(argv[i],"--block") && v>=1 && v<=WINDOW && floor(v)==v) block=(size_t)v;
        else if (tx && !strcmp(argv[i],"--frames") && v>=1 && v<=UINT32_MAX/WINDOW && floor(v)==v)
            frames=(size_t)v;
        else return usage();
    }
    size_t n=0;
    double *input=read_signal(argv[2],&n);
    if (!input || (tx ? n!=DG_NIPKOW_PIXELS : n%WINDOW!=0)) {
        fprintf(stderr,"Expected %d samples%s\n",tx ? DG_NIPKOW_PIXELS : WINDOW,tx ? "" : " per window");
        free(input);
        return 1;
    }
    if (!tx) frames=n/WINDOW;
    dg_nipkow *disc=dg_nipkow_create(config,tx ? input : NULL);
    size_t size=tx ? WINDOW : DG_NIPKOW_PIXELS;
    double *output=malloc(size*sizeof(*output));
    bool ok=false;
    if (!disc || !output) {
        fprintf(stderr,"Check disc parameters, light range [0,1] and available memory\n");
        goto done;
    }
    FILE *file=fopen(argv[3],"wbx");
    if (!file) { perror(argv[3]); goto done; }
    puts("window,first_sample,phase_start_steps,phase_end_steps");
    ok=true;
    for (size_t f=0;ok && f<frames;f++) {
        double phase=dg_nipkow_phase(disc);
        if (!tx) memset(output,0,size*sizeof(*output));
        for (size_t i=0;ok && i<WINDOW;i+=block) {
            size_t len=block<WINDOW-i ? block : WINDOW-i;
            ok=tx ? dg_nipkow_transmit(disc,output+i,len)
                  : dg_nipkow_receive(disc,input+f*WINDOW+i,len,output);
        }
        if (ok) ok=write_samples(file,output,size);
        if (ok) printf("%zu,%zu,%.12f,%.12f\n",f,f*WINDOW,phase,dg_nipkow_phase(disc));
    }
    if (fclose(file) || fflush(stdout) || ferror(stdout)) ok=false;
    if (!ok) fprintf(stderr,"Cannot complete output to %s or stdout\n",argv[3]);
done:
    free(output);
    dg_nipkow_destroy(disc);
    free(input);
    return ok ? 0 : 1;
}
