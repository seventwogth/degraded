// Standalone diagnostic. Read the receiver's Y' before RGB conversion without
// changing the public API. Link pal625.c, pal_pll.c, frontend.c and timebase.c.
#include <stdio.h>
#include "pal.c"

typedef struct {
    dg_pal_receiver *receiver;
    FILE *out;
    size_t rows;
} capture;

static bool observe(void *context,const dg_pal_line *line) {
    capture *c=context;
    if (!line->field || dg_pal625_row(line->number-1)<0) return true;
    // Store pre-RGB Y' and the luma reconstructed from quantized RGB side by side.
    float pair[DG_PAL_WIDTH][2];
    for (int j=0;j<DG_PAL_WIDTH;j++) {
        const uint8_t *rgb=line->rgb+3*j;
        pair[j][0]=(float)(255*c->receiver->f.y[j]);
        pair[j][1]=(float)(.299*rgb[0]+.587*rgb[1]+.114*rgb[2]);
    }
    c->rows++;
    return fwrite(pair,sizeof pair,1,c->out)==1;
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    FILE *in=fopen(argv[1],"rb");
    if (!in) return 1;
    capture c={.receiver=dg_pal_receiver_create(5),.out=fopen(argv[2],"wbx")};
    if (!c.receiver || !c.out) return 1;
    float raw[4096];
    double wave[4096],sync[4096],charge=0;
    double alpha=-expm1(-1./(DG_PAL_RATE*620.*510e-12));
    size_t n;
    while ((n=fread(raw,sizeof(float),4096,in))!=0) {
        for (size_t i=0;i<n;i++) {
            wave[i]=raw[i];
            charge+=alpha*(wave[i]-charge);
            sync[i]=charge;
        }
        if (!dg_pal_decode(c.receiver,wave,sync,n,observe,&c)) return 1;
    }
    dg_pal_receiver_destroy(c.receiver);
    int failed=ferror(in) || !c.rows || c.rows%576;
    fclose(in);
    return fclose(c.out) || failed;
}
