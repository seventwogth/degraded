#include "tape_internal.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(double)==8 && FLT_RADIX==2 && DBL_MANT_DIG==53 && DBL_MAX_EXP==1024,
               "Tape images need IEEE binary64");

// v1. All integers and binary64 words are little endian. The format includes
// the model version: changing the relay distribution requires a new version.
static const uint8_t magic[8]={'D','G','T','A','P','E',1,0};
enum { HEADER=56, MARK=24, CELL=8*(1+DG_MAGNETIC_GROUPS) };

static void put(uint8_t *p,uint64_t x,int n) {
    for (int i=0;i<n;++i) { p[i]=(uint8_t)x; x>>=8; }
}

static uint64_t get(const uint8_t *p,int n) {
    uint64_t x=0;
    while (n) x=(x<<8)|p[--n];
    return x;
}

static void encode(uint8_t *p,double value) {
    uint64_t bits;
    memcpy(&bits,&value,8);
    put(p,bits,8);
}

static double decode(const uint8_t *p) {
    uint64_t bits=get(p,8);
    double x;
    memcpy(&x,&bits,8);
    return x;
}

static bool store(FILE *f,const dg_tape *t) {
    uint8_t h[HEADER]={0},row[CELL];
    memcpy(h,magic,8);
    put(h+8,t->rate,4);
    put(h+12,DG_MAGNETIC_GROUPS,4);
    put(h+16,t->count,8);
    put(h+24,t->defect_count,8);
    put(h+32,t->noise_seed,4);
    encode(h+40,t->noise_peak);
    encode(h+48,dg_tape_length_mm(t));
    if (!fwrite(h,HEADER,1,f)) return false;
    for (size_t i=0;i<t->defect_count;++i) {
        encode(row,t->defects[i].center_mm);
        encode(row+8,t->defects[i].width_mm);
        encode(row+16,t->defects[i].depth);
        if (!fwrite(row,MARK,1,f)) return false;
    }
    for (size_t i=0;i<t->count;++i) {
        encode(row,t->mm[i]);
        for (int j=0;j<DG_MAGNETIC_GROUPS;++j) encode(row+8*(j+1),t->cells[i].boundary[j]);
        if (!fwrite(row,CELL,1,f)) return false;
    }
    return true;
}

bool dg_tape_save(const dg_tape *t,const char *path) {
    if (!t || !t->cells || !path) return false;
    FILE *f=fopen(path,"wbx");
    if (!f) return false;
    bool ok=store(f,t);
    if (fclose(f)) ok=false;
    if (!ok) remove(path);
    return ok;
}

static dg_tape *restore(FILE *f) {
    uint8_t h[HEADER],row[CELL];
    long bytes;
    if (fseek(f,0,SEEK_END) || (bytes=ftell(f))<HEADER || fseek(f,0,SEEK_SET) ||
        !fread(h,HEADER,1,f) || memcmp(h,magic,8) ||
        get(h+12,4)!=DG_MAGNETIC_GROUPS || get(h+36,4)) return NULL;
    uint64_t count=get(h+16,8),marks=get(h+24,8),payload=(uint64_t)bytes-HEADER;
    double peak=decode(h+40),end=decode(h+48);
    if (marks>SIZE_MAX || count>SIZE_MAX || marks>payload/MARK ||
        (payload-marks*MARK)%CELL || (payload-marks*MARK)/CELL!=count ||
        !(end>0 && isfinite(end) && peak>=0 && isfinite(peak))) return NULL;
    dg_tape *t=dg_tape_allocate((uint32_t)get(h+8,4),(size_t)count,(size_t)marks,true);
    if (!t) return NULL;
    t->noise_seed=(uint32_t)get(h+32,4);
    t->noise_peak=peak;
    t->mm[count]=end;
    for (size_t i=0;i<marks;++i) {
        if (!fread(row,MARK,1,f)) goto invalid;
        t->defects[i]=(dg_tape_defect){decode(row),decode(row+8),decode(row+16)};
        if (!dg_tape_valid_mark(t->defects+i,end)) goto invalid;
    }
    for (size_t i=0;i<count;++i) {
        if (!fread(row,CELL,1,f)) goto invalid;
        double mm=decode(row);
        if (!(mm<end && (i ? mm>t->mm[i-1] : mm==0))) goto invalid;
        t->mm[i]=mm;
        for (int j=0;j<DG_MAGNETIC_GROUPS;++j) {
            double q=decode(row+8*(j+1));
            if (!(fabs(q)<=.8)) goto invalid;
            t->cells[i].boundary[j]=q;
        }
        t->level[i]=dg_magnetic_level(t->cells+i)+dg_tape_noise_at(t,i);
    }
    return t;
invalid:
    dg_tape_destroy(t);
    return NULL;
}

dg_tape *dg_tape_load(const char *path) {
    if (!path) return NULL;
    FILE *f=fopen(path,"rb");
    if (!f) return NULL;
    dg_tape *t=restore(f);
    fclose(f);
    return t;
}
