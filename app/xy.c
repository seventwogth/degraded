#include "degraded/xy.h"
#include "samples.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int usage(void) {
    fprintf(stderr,"degraded_xy XY.f32 DOSE.f32 LIGHT.f32 [--z Z.f32] [--rate 48000]\n"
                   "  [--decay-ms 8] [--sigma-px 1.2] [--bandwidth-hz 0]\n"
                   "  [--window PAIRS] [--block 1024] [--dark WINDOWS]\n"
                   "Packed f32le stereo XY volts, optional mono current Z, 512x512 planes.\n"
                   "Default exposure spans the input. CSV totals on stdout. Outputs must be new.\n");
    return 2;
}

int main(int argc,char **argv) {
    if (argc<4 || argc%2) return usage();
    dg_xy_config config={48000,.008,1.2,0};
    size_t window=0,block=1024,dark=0;
    const char *zpath=NULL;
    for (int i=4;i<argc;i+=2) {
        const char *key=argv[i];
        if (!strcmp(key,"--z")) { zpath=argv[i+1]; continue; }
        char *end;
        errno=0;
        double v=strtod(argv[i+1],&end);
        if (errno || end==argv[i+1] || *end || !isfinite(v)) return usage();
        if (!strcmp(key,"--decay-ms")) config.decay_s=v*.001;
        else if (!strcmp(key,"--sigma-px")) config.sigma_px=v;
        else if (!strcmp(key,"--bandwidth-hz")) config.bandwidth_hz=v;
        else if (v<0 || v>UINT32_MAX || v!=floor(v)) return usage();
        else if (!strcmp(key,"--rate") && v<=192000) config.rate=(unsigned)v;
        else if (!strcmp(key,"--window") && v>=1) window=(size_t)v;
        else if (!strcmp(key,"--block") && v>=1) block=(size_t)v;
        else if (!strcmp(key,"--dark")) dark=(size_t)v;
        else return usage();
    }
    dg_xy *scope=dg_xy_create(config);
    if (!scope) return usage();
    size_t count=0,nz=0;
    double *xy=read_signal(argv[1],&count),*z=zpath ? read_signal(zpath,&nz) : NULL;
    double *dose=malloc(DG_XY_PIXELS*sizeof(*dose)),*light=malloc(DG_XY_PIXELS*sizeof(*light));
    FILE *energy=NULL,*image=NULL;
    bool ok=false;
    size_t pairs=count/2;
    if (!window) window=pairs;
    if (!xy || !pairs || count%2 || (zpath && (!z || nz!=pairs)) || pairs%window ||
        dark>(SIZE_MAX-pairs)/window) {
        fprintf(stderr,"Need complete XY pairs, matching Z and whole exposure windows\n");
        goto done;
    }
    if (!dose || !light) { fprintf(stderr,"Cannot allocate screen\n"); goto done; }
    for (size_t i=0;i<pairs;i++) {
        if (fabs(xy[2*i])>2 || fabs(xy[2*i+1])>2 || (z && (z[i]<0 || z[i]>1))) {
            fprintf(stderr,"XY outside [-2,2] or Z outside [0,1] at pair %zu\n",i);
            goto done;
        }
    }
    energy=fopen(argv[2],"wbx");
    if (!energy) { perror(argv[2]); goto done; }
    image=fopen(argv[3],"wbx");
    if (!image) {
        perror(argv[3]);
        fclose(energy);
        energy=NULL;
        if (remove(argv[2])) perror(argv[2]);
        goto done;
    }
    puts("window,first_pair,dose_s,light_s,peak_s");
    for (size_t first=0;first<pairs+dark*window;first+=window) {
        if (!dg_xy_begin(scope,window,dose,light)) goto done;
        if (first>=pairs) {
            if (!dg_xy_draw(scope,NULL,NULL,window)) goto done;
        } else {
            for (size_t pos=first;dg_xy_remaining(scope);) {
                size_t n=dg_xy_remaining(scope);
                if (n>block) n=block;
                if (!dg_xy_draw(scope,xy+2*pos,z ? z+pos : NULL,n)) goto done;
                pos+=n;
            }
        }
        if (!write_samples(energy,dose,DG_XY_PIXELS) || !write_samples(image,light,DG_XY_PIXELS)) {
            fprintf(stderr,"Cannot write XY exposure\n");
            goto done;
        }
        double total=0,emitted=0,peak=0;
        for (int i=0;i<DG_XY_PIXELS;i++) {
            total+=dose[i];
            emitted+=light[i];
            if (light[i]>peak) peak=light[i];
        }
        printf("%zu,%zu,%.12g,%.12g,%.12g\n",first/window,first,total,emitted,peak);
    }
    ok=!fflush(stdout) && !ferror(stdout);
done:
    if (image && fclose(image)) ok=false;
    if (energy && fclose(energy)) ok=false;
    free(dose);
    free(light);
    free(xy);
    free(z);
    dg_xy_destroy(scope);
    return ok ? 0 : 1;
}
