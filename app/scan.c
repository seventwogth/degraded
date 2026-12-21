#include "degraded/scan.h"
#include "samples.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int usage(void) {
    fprintf(stderr,"degraded_scan gray|m1 encode IN.rgb OUT.f32\n"
                   "degraded_scan gray|m1 decode IN.f32 OUT.rgb [both|time|tone|none [WINDOW]]\n"
                   "Packed RGB24 160x120 (gray) or 320x256 (m1). Mono f32le at 48000 Hz.\n"
                   "Decode writes a CSV trace to stdout. Odd window size 65..145, default 81.\n");
    return 2;
}

int main(int argc,char **argv) {
    if (argc<5 || argc>7) return usage();
    dg_scan_mode mode;
    if (!strcmp(argv[1],"gray")) mode=DG_SCAN_GRAY;
    else if (!strcmp(argv[1],"m1")) mode=DG_SCAN_M1;
    else return usage();
    bool decode=!strcmp(argv[2],"decode");
    if (!decode && (argc!=5 || strcmp(argv[2],"encode"))) return usage();
    const char *flags=argc>=6 ? argv[5] : "both";
    dg_scan_receiver rx={.correct_time=!strcmp(flags,"both") || !strcmp(flags,"time"),
                         .correct_tone=!strcmp(flags,"both") || !strcmp(flags,"tone"),.window=81};
    if (!rx.correct_time && !rx.correct_tone && strcmp(flags,"none")) return usage();
    if (argc==7) {
        char *end;
        long n=strtol(argv[6],&end,10);
        if (*end || n<65 || n>145 || !(n%2)) return usage();
        rx.window=(unsigned)n;
    }
    dg_scan_format f=dg_scan_get_format(mode);
    size_t bytes=3*f.width*f.height,n=f.samples;
    uint8_t *rgb=malloc(bytes);
    double *audio=decode ? read_signal(argv[3],&n) : malloc(n*sizeof(*audio));
    dg_scan_line *trace=decode ? calloc(f.height,sizeof(*trace)) : NULL;
    bool ok=false;
    if (!rgb || !audio || (decode && !trace)) goto done;
    if (decode) {
        if (!dg_scan_decode(mode,audio,n,rx,rgb,trace)) {
            fprintf(stderr,"Cannot lock to header and lines in %s\n",argv[3]);
            goto done;
        }
    } else {
        FILE *input=fopen(argv[3],"rb");
        if (!input) { perror(argv[3]); goto done; }
        bool complete=fread(rgb,1,bytes,input)==bytes && fgetc(input)==EOF && !ferror(input);
        fclose(input);
        if (!complete) { fprintf(stderr,"Expected %zu RGB bytes\n",bytes); goto done; }
        if (!dg_scan_encode(mode,rgb,audio)) goto done;
    }
    FILE *output=fopen(argv[4],"wbx");
    if (!output) { perror(argv[4]); goto done; }
    ok=decode ? fwrite(rgb,1,bytes,output)==bytes : write_samples(output,audio,n);
    if (fclose(output)) ok=false;
    if (ok && decode) {
        puts("row,sync_end_sample,detected,speed_ratio,missing");
        for (unsigned y=0;y<f.height;y++)
            printf("%u,%.4f,%u,%.9f,%u\n",y,trace[y].sync_end,(unsigned)trace[y].detected,
                   trace[y].speed,trace[y].missing);
        if (fflush(stdout) || ferror(stdout)) ok=false;
    }
done:
    free(trace);
    free(audio);
    free(rgb);
    return ok ? 0 : 1;
}
