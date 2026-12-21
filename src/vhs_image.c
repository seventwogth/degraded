#include "vhs_internal.h"
#include "binary.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

_Static_assert(sizeof(float)==4 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128,
               "VHS blanking needs IEEE binary32");

static const uint8_t magic[8]={'D','G','V','H','S',0,1,0};
enum { HEADER=80, LINE=40, POINT=8, BLOCK=2048 };

static bool write_points(FILE *f,const vhs_point *points,size_t count) {
    uint8_t buf[POINT*BLOCK];
    for (size_t i=0;i<count;) {
        size_t n=count-i;
        if (n>BLOCK) n=BLOCK;
        for (size_t j=0;j<n;++j) {
            const vhs_point *p=points+i+j;
            uint8_t *b=buf+j*POINT;
            put(b,(uint16_t)p->i,2);
            put(b+2,(uint16_t)p->q,2);
            put(b+4,(uint16_t)p->u,2);
            put(b+6,(uint16_t)p->v,2);
        }
        if (fwrite(buf,POINT,n,f)!=n) return false;
        i+=n;
    }
    return true;
}

// V2 covers the tape with consecutive runs. Only mixed runs store
// additional bands. The final population is always backed by samples.
static bool write_run(FILE *f,const vhs_point *plain,size_t count,const vhs_span *s) {
    uint8_t buf[12];
    size_t n=s ? s->layers : 1;
    put(buf,count,8);
    put(buf+8,n,4);
    if (!fwrite(buf,12,1,f)) return false;
    for (size_t j=0;j<n;++j) {
        const vhs_point *p=s ? s->layer[j].points : plain;
        uint32_t limit=s ? s->layer[j].limit : UINT16_MAX;
        put(buf,limit | (p ? 0x10000u : 0),4);
        if (!fwrite(buf,4,1,f) || (p && !write_points(f,p,count))) return false;
    }
    return true;
}

static bool store(FILE *f,const dg_vhs_tape *t) {
    uint8_t h[HEADER],buf[POINT*BLOCK];
    memcpy(h,magic,8);
    if (t->spans) h[6]=2;
    put(h+8,DG_PAL_RATE,4);
    put(h+12,DG_PAL_FIELD,4);
    put(h+16,t->count,8);
    put(h+24,t->lines,8);
    put(h+32,t->blank_count,8);
    put(h+40,t->seed,4);
    put(h+44,t->map,4);
    encode(h+48,t->dropouts);
    encode(h+56,t->scar.x_mm);
    encode(h+64,t->scar.y_mm);
    encode(h+72,t->scar.radius_mm);
    if (!fwrite(h,HEADER,1,f)) return false;
    for (size_t i=0;i<t->lines;++i) {
        const vhs_line *l=t->line+i;
        put(buf,l->start,8);
        put(buf+8,l->origin,8);
        encode(buf+16,l->burst_v);
        encode(buf+24,l->burst_rad);
        put(buf+32,l->number,4);
        put(buf+36,l->field,2);
        put(buf+38,l->sign+1,2);
        if (!fwrite(buf,LINE,1,f)) return false;
    }
    for (size_t i=0;i<t->blank_count;) {
        size_t n=t->blank_count-i;
        if (n>BLOCK) n=BLOCK;
        for (size_t j=0;j<n;++j) {
            uint32_t bits;
            memcpy(&bits,t->blank+i+j,4);
            put(buf+4*j,bits,4);
        }
        if (fwrite(buf,4,n,f)!=n) return false;
        i+=n;
    }
    if (!t->spans) return write_points(f,t->point,t->count);
    size_t at=0;
    for (const vhs_span *s=t->spans;s;s=s->next) {
        if (s->start>at && !write_run(f,t->point+at,s->start-at,NULL)) return false;
        if (!write_run(f,NULL,s->count,s)) return false;
        at=s->start+s->count;
    }
    return at==t->count || write_run(f,t->point+at,t->count-at,NULL);
}

bool dg_vhs_save(const dg_vhs_tape *t,const char *path) {
    if (!t || !path) return false;
    FILE *f=fopen(path,"wbx");
    if (!f) return false;
    bool ok=store(f,t);
    if (fclose(f)) ok=false;
    if (!ok) remove(path);
    return ok;
}

static int16_t component(const uint8_t *p) {
    int32_t x=(int32_t)get(p,2);
    return (int16_t)(x>=32768 ? x-65536 : x);
}

static bool read_points(FILE *f,vhs_point *points,size_t count) {
    uint8_t buf[POINT*BLOCK];
    for (size_t i=0;i<count;) {
        size_t n=count-i;
        if (n>BLOCK) n=BLOCK;
        if (fread(buf,POINT,n,f)!=n) return false;
        for (size_t j=0;j<n;++j) {
            const uint8_t *b=buf+j*POINT;
            points[i+j]=(vhs_point){component(b),component(b+2),component(b+4),component(b+6)};
        }
        i+=n;
    }
    return true;
}

static bool read_runs(FILE *f,dg_vhs_tape *t,uint64_t bytes) {
    uint8_t buf[12];
    vhs_span **tail=&t->spans;
    for (size_t at=0;at<t->count;) {
        if (bytes<12 || !fread(buf,12,1,f)) return false;
        bytes-=12;
        uint64_t count=get(buf,8),n=get(buf+8,4);
        if (!count || count>t->count-at || !n || n>UINT16_MAX || n>bytes/4 ||
            count>(bytes-n*4)/POINT) return false;
        vhs_span *s=NULL;
        if (n>1) {
            s=vhs_span_create(at,(size_t)count,(size_t)n);
            if (!s) return false;
            *tail=s;
            tail=&s->next;
        }
        uint32_t prev=0;
        for (size_t j=0;j<n;++j) {
            if (bytes<4 || !fread(buf,4,1,f)) return false;
            bytes-=4;
            uint32_t tag=(uint32_t)get(buf,4),limit=tag&UINT16_MAX;
            if (tag>0x1ffff || limit<=prev || (j+1==n && tag!=0x1ffff)) return false;
            prev=limit;
            if (s) s->layer[j].limit=(uint16_t)limit;
            if (tag&0x10000) {
                if (count>bytes/POINT) return false;
                vhs_point *p=t->point+at;
                if (s) p=s->layer[j].points=malloc((size_t)count*sizeof(*p));
                if (!p || !read_points(f,p,(size_t)count)) return false;
                bytes-=count*POINT;
            }
        }
        if (s) vhs_project(t,s);
        at+=(size_t)count;
    }
    return !bytes && t->spans;
}

static dg_vhs_tape *restore(FILE *f) {
    uint8_t h[HEADER],buf[POINT*BLOCK];
    long bytes;
    if (fseek(f,0,SEEK_END) || (bytes=ftell(f))<HEADER || fseek(f,0,SEEK_SET) ||
        !fread(h,HEADER,1,f) || memcmp(h,magic,6) || h[7] || (h[6]!=1 && h[6]!=2) ||
        get(h+8,4)!=DG_PAL_RATE || get(h+12,4)!=DG_PAL_FIELD) return NULL;
    uint64_t count=get(h+16,8),lines=get(h+24,8),blanks=get(h+32,8);
    uint64_t payload=(uint64_t)bytes-HEADER;
    // Check the entire extent before allocating or trusting any line offsets.
    if (!lines || lines>count/(ACTIVE+W) || lines>SIZE_MAX/sizeof(vhs_line) ||
        count>SIZE_MAX/sizeof(double) || count>SIZE_MAX/sizeof(vhs_point) ||
        blanks>count || lines>payload/LINE) return NULL;
    payload-=lines*LINE;
    if (blanks>payload/4) return NULL;
    payload-=blanks*4;
    if (count>payload/POINT || (h[6]==1 && payload!=count*POINT)) return NULL;
    dg_vhs_tape *t=calloc(1,sizeof(*t));
    if (!t) return NULL;
    t->count=(size_t)count;
    t->lines=(size_t)lines;
    t->seed=(uint32_t)get(h+40,4);
    t->map=(uint32_t)get(h+44,4);
    t->dropouts=decode(h+48);
    t->scar=(dg_vhs_scar){decode(h+56),decode(h+64),decode(h+72)};
    if (!vhs_valid_medium(t)) goto invalid;
    t->line=malloc(t->lines*sizeof(*t->line));
    if (!t->line) goto invalid;
    for (size_t i=0;i<t->lines;++i) {
        if (!fread(buf,LINE,1,f)) goto invalid;
        t->line[i]=(vhs_line){get(buf,8),get(buf+8,8),decode(buf+16),decode(buf+24),
                              (unsigned)get(buf+36,2),(unsigned)get(buf+32,4),(int)get(buf+38,2)-1};
    }
    if (!vhs_layout(t,&t->blank_count) || t->blank_count!=blanks) goto invalid;
    t->blank=malloc(t->blank_count*sizeof(*t->blank));
    t->point=malloc(t->count*sizeof(*t->point));
    if (!t->blank || !t->point) goto invalid;
    for (size_t i=0;i<t->blank_count;) {
        size_t n=t->blank_count-i;
        if (n>BLOCK) n=BLOCK;
        if (fread(buf,4,n,f)!=n) goto invalid;
        for (size_t j=0;j<n;++j) {
            uint32_t bits=(uint32_t)get(buf+4*j,4);
            memcpy(t->blank+i+j,&bits,4);
            if (!isfinite(t->blank[i+j])) goto invalid;
        }
        i+=n;
    }
    if (h[6]==1) {
        if (!read_points(f,t->point,t->count)) goto invalid;
    } else if (!read_runs(f,t,payload)) goto invalid;
    return t;
invalid:
    dg_vhs_destroy(t);
    return NULL;
}

dg_vhs_tape *dg_vhs_load(const char *path) {
    if (!path) return NULL;
    FILE *f=fopen(path,"rb");
    if (!f) return NULL;
    dg_vhs_tape *t=restore(f);
    fclose(f);
    return t;
}
