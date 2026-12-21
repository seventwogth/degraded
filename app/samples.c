#include "samples.h"

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(float)==4 && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128,
               "Signal files need IEEE binary32");

double *read_signal(const char *path,size_t *length) {
    FILE *file=fopen(path,"rb");
    if (!file) { perror(path); return NULL; }
    long bytes;
    if (fseek(file,0,SEEK_END) || (bytes=ftell(file))<=0 || bytes%4 ||
        (uintmax_t)bytes/4>SIZE_MAX/sizeof(double) || fseek(file,0,SEEK_SET)) {
        fprintf(stderr,"%s: expected a non-empty file of complete float32 samples\n",path);
        fclose(file);
        return NULL;
    }
    *length=(size_t)(bytes/4);
    double *samples=malloc(*length*sizeof(*samples));
    if (!samples) { fclose(file); return NULL; }
    for (size_t i=0;i<*length;++i) {
        uint8_t b[4];
        if (fread(b,1,4,file)!=4) {
            fprintf(stderr,"%s: short read\n",path);
            free(samples);
            fclose(file);
            return NULL;
        }
        uint32_t bits=(uint32_t)b[0] | (uint32_t)b[1]<<8 | (uint32_t)b[2]<<16 | (uint32_t)b[3]<<24;
        float v;
        memcpy(&v,&bits,sizeof v);
        if (!isfinite(v)) {
            fprintf(stderr,"%s: non-finite sample at %zu\n",path,i);
            free(samples);
            fclose(file);
            return NULL;
        }
        samples[i]=v;
    }
    fclose(file);
    return samples;
}

bool write_signal(const char *path,const double *samples,size_t count) {
    FILE *file=fopen(path,"wb");
    if (!file) { perror(path); return false; }
    bool ok=write_samples(file,samples,count);
    return fclose(file)==0 && ok;
}

bool write_samples(FILE *file,const double *samples,size_t count) {
    for (size_t i=0;i<count;++i) {
        if (!(fabs(samples[i])<=FLT_MAX)) return false;
        float v=(float)samples[i];
        uint32_t bits;
        memcpy(&bits,&v,sizeof bits);
        uint8_t b[4]={(uint8_t)bits,(uint8_t)(bits>>8),(uint8_t)(bits>>16),(uint8_t)(bits>>24)};
        if (fwrite(b,1,4,file)!=4) return false;
    }
    return true;
}
