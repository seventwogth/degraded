#include "degraded/copier.h"
#include "samples.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int usage(void) {
    fprintf(stderr,"degraded_copier read|print|copy W H IN.f32 OUT.f32 [options]\n"
            "Packed f32le reflectance or exposure in [0,1]. Output must be new.\n"
            "  --grid DOTS_PER_MM        --pose DX_MM DY_MM SCALE\n"
            "  --optics SIGMA_MM NOISE   --develop THRESHOLD WIDTH\n"
            "  --transfer MEAN NOISE FUSE_MM   --paper WHITE BLACK TEXTURE\n"
            "  --glass X_MM Y_MM SIGMA_MM PEAK\n"
            "  --drum X_MM Y_MM SIGMA_MM PEAK PITCH_MM\n"
            "  --seeds READING SHEET\n");
    return 2;
}

static bool integer(const char *s,uint32_t *out) {
    char *end;
    errno=0;
    unsigned long n=strtoul(s,&end,10);
    if (errno || *s<'0' || *s>'9' || *end || n>UINT32_MAX) return false;
    *out=(uint32_t)n;
    return true;
}

static bool parameters(char **args,int count,double **dest,int n) {
    if (count<n) return false;
    for (int i=0;i<n;i++) {
        char *end;
        double v=strtod(args[i],&end);
        if (end==args[i] || *end || !isfinite(v)) return false;
        *dest[i]=v;
    }
    return true;
}

int main(int argc,char **argv) {
    if (argc<6) return usage();
    bool read=strcmp(argv[1],"print")!=0,print=strcmp(argv[1],"read")!=0;
    uint32_t w,h,reading=0,paper=0;
    if ((read && print && strcmp(argv[1],"copy")) || !integer(argv[2],&w) ||
        !integer(argv[3],&h) || !w || !h || w>INT_MAX || h>INT_MAX ||
        h>SIZE_MAX/sizeof(double)/w) return usage();
    dg_copier c={.dots_per_mm=10,.optics_mm=.075,.fuse_mm=.05,.threshold=.49,
                 .transition=.93,.transfer=.98,.paper=.94,.toner=.04};
    dg_copy_pose p={0,0,1};
    for (int i=6;i<argc;) {
        const char *flag=argv[i++];
        if (!strcmp(flag,"--seeds")) {
            if (argc-i<2 || !integer(argv[i],&reading) || !integer(argv[i+1],&paper)) return usage();
            i+=2;
            continue;
        }
        struct option { const char *name; int n; double *values[5]; } options[]={
            {"--grid",1,{&c.dots_per_mm}},
            {"--pose",3,{&p.dx_mm,&p.dy_mm,&p.scale}},
            {"--optics",2,{&c.optics_mm,&c.read_noise}},
            {"--develop",2,{&c.threshold,&c.transition}},
            {"--transfer",3,{&c.transfer,&c.transfer_noise,&c.fuse_mm}},
            {"--paper",3,{&c.paper,&c.toner,&c.texture}},
            {"--glass",4,{&c.glass.x_mm,&c.glass.y_mm,&c.glass.sigma_mm,&c.glass.peak}},
            {"--drum",5,{&c.drum.x_mm,&c.drum.y_mm,&c.drum.sigma_mm,&c.drum.peak,&c.drum_pitch_mm}}
        };
        size_t k=0,count=sizeof options/sizeof options[0];
        while (k<count && strcmp(flag,options[k].name)) k++;
        if (k==count || !parameters(argv+i,argc-i,options[k].values,options[k].n)) return usage();
        i+=options[k].n;
    }
    size_t n=0;
    double *input=read_signal(argv[4],&n);
    if (!input || n!=(size_t)w*h) {
        fprintf(stderr,"Expected %zu samples in %s\n",(size_t)w*h,argv[4]);
        free(input);
        return 1;
    }
    double *output=malloc(n*sizeof(*output));
    bool ok=output!=NULL;
    if (ok && read) ok=dg_copier_read(&c,w,h,input,p,reading,output);
    if (ok && print) {
        if (read) {
            double *swap=output;
            output=input;
            input=swap;
        }
        ok=dg_copier_print(&c,w,h,input,paper,output);
    }
    if (!ok) fprintf(stderr,"Check copier settings, sample range and available memory\n");
    else {
        FILE *file=fopen(argv[5],"wbx");
        if (!file) { perror(argv[5]); ok=false; }
        else {
            ok=write_samples(file,output,n);
            if (fclose(file)) ok=false;
            if (!ok) fprintf(stderr,"Cannot write %s\n",argv[5]);
        }
    }
    free(output);
    free(input);
    return ok ? 0 : 1;
}
