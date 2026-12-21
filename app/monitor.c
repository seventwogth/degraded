// Internal field-stream reader for render.py. The optical path continues
// across recordings. Presentation modes never enter the camera.
#include "feedback.h"
#include "raster.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W=DG_CRT_WIDTH, H=DG_PAL_ROWS, N=W*H };

static bool view(unsigned mode,uint8_t *rgb,double *gray,uint8_t *codes) {
    if (!mode) return true;
    for (int i=0;i<N;i++)
        gray[i]=(.299*rgb[3*i]+.587*rgb[3*i+1]+.114*rgb[3*i+2])/255;
    if (mode==4) {
        for (int y=0;y<H;y+=16) for (int x=0;x<W;x+=8) {
            uint8_t mask[8];
            dg_ascii(gray+y*W+x,W,mask);
            for (int i=0;i<8;i++) for (int j=0;j<16;j++)
                codes[(y+j)*W+x+i]=(mask[j/2] & (128>>i)) ? 255 : 0;
        }
    } else if (!dg_quantize(gray,codes,W,H,mode==1 ? 4 : 2,(dg_method)(mode-1))) return false;
    for (int i=0;i<N;i++) memset(rgb+3*i,codes[i],3);
    return true;
}

int main(int argc,char **argv) {
    if (argc<7) {
        fputs("degraded_monitor OUT.rgb TRACE.csv EXPOSURE_MS DECAY_MS DELAY_FIELDS RASTER...\n"
              "stdin: input gain zoom degrees black view per field, last setting held\n",stderr);
        return 2;
    }
    char *end;
    unsigned long delay=strtoul(argv[5],&end,10);
    if (*end || !delay || delay>25) return 2;
    double exposure=strtod(argv[3],&end);
    if (*end) return 2;
    double decay=strtod(argv[4],&end);
    if (*end) return 2;
    feedback *loop=feedback_create((unsigned)delay,exposure*.001,decay*.001);
    if (!loop) return 2;
    double *gray=malloc(N*sizeof(double));
    uint8_t *rgb=malloc(4*N);
    dg_pal_line *lines=calloc(RASTER_LIMIT,sizeof(*lines));
    FILE *out=fopen(argv[1],"wbx"), *log=fopen(argv[2],"wx");
    uint64_t field=0;
    bool ok=gray && rgb && lines && out && log;
    if (ok) ok=fputs("field,input,gain,zoom,degrees,black,view,light\n",log)>=0;
    loop_settings s={0};
    unsigned mode=0;
    for (int i=6;ok && i<argc;i++) {
        FILE *f=fopen(argv[i],"rb");
        if (!f) { perror(argv[i]); ok=false; break; }
        uint64_t first=field;
        int ch;
        while (ok && (ch=fgetc(f))!=EOF) {
            ungetc(ch,f);
            size_t n;
            double mean;
            int k=fscanf(stdin,"%lf%lf%lf%lf%lf%u",&s.input,&s.gain,&s.zoom,&s.angle,&s.black,&mode);
            ok=(k==6 || (field && k==EOF && feof(stdin))) && mode<=4 &&
                raster_read(f,lines,&n,field) && feedback_field(loop,lines,n,s,rgb,&mean) &&
                view(mode,rgb,gray,rgb+3*N) && fwrite(rgb,3*N,1,out)==1 &&
                fprintf(log,"%" PRIu64 ",%g,%g,%g,%g,%g,%u,%.9g\n",
                        field,s.input,s.gain,s.zoom,s.angle,s.black,mode,mean)>0;
            if (ok) field++;
        }
        if (first==field || ferror(f)) ok=false;
        fclose(f);
        if (ok) fprintf(stderr,"CRT: %" PRIu64 " fields\n",field);
    }
    if (out && fclose(out)) ok=false;
    if (log && fclose(log)) ok=false;
    free(lines);
    free(rgb);
    free(gray);
    feedback_destroy(loop);
    if (!ok) fprintf(stderr,"Monitor failed at field %" PRIu64 "\n",field);
    return ok ? 0 : 1;
}
