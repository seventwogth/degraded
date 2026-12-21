#include "raster.h"
#include <math.h>

bool raster_write(const char *path,const dg_pal_line *lines,size_t count,size_t fields) {
    FILE *f=fopen(path,"wbx");
    if (!f) { perror(path); return false; }
    size_t next=0;
    bool ok=true;
    for (size_t k=0;ok && k<fields;k++) {
        size_t start=k*DG_PAL_FIELD, first=next;
        while (next<count && lines[next].start<start+DG_PAL_FIELD) next++;
        if (next-first>RASTER_LIMIT) { ok=false; break; }
        uint32_t n=(uint32_t)(next-first);
        ok=fwrite(&n,sizeof n,1,f)==1;
        for (size_t i=first;ok && i<next;i++) {
            const dg_pal_line *l=lines+i;
            uint32_t id[2]={(uint32_t)(l->start-start),l->number};
            double beam[3]={l->h_error,l->v_error,l->expansion};
            ok=fwrite(id,sizeof id,1,f)==1 && fwrite(beam,sizeof beam,1,f)==1 &&
                fwrite(l->rgb,sizeof l->rgb,1,f)==1;
        }
    }
    return fclose(f)==0 && ok && next==count;
}

bool raster_read(FILE *f,dg_pal_line *lines,size_t *count,uint64_t field) {
    uint32_t n;
    if (fread(&n,sizeof n,1,f)!=1 || n>RASTER_LIMIT) return false;
    for (uint32_t i=0;i<n;i++) {
        uint32_t id[2];
        double beam[3];
        if (fread(id,sizeof id,1,f)!=1 || fread(beam,sizeof beam,1,f)!=1 ||
            id[0]>=DG_PAL_FIELD || !id[1] || id[1]>625 || dg_pal625_row(id[1]-1)<0 ||
            !isfinite(beam[0]) || !isfinite(beam[1]) || !isfinite(beam[2])) return false;
        dg_pal_line *l=lines+i;
        l->start=field*DG_PAL_FIELD+id[0];
        l->number=id[1];
        l->h_error=beam[0]; l->v_error=beam[1]; l->expansion=beam[2];
        if (fread(l->rgb,sizeof l->rgb,1,f)!=1) return false;
    }
    *count=n;
    return true;
}
