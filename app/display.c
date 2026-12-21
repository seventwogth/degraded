#include "display.h"
#include "degraded/display.h"

#include <math.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>

enum { W=DG_CRT_WIDTH, H=DG_PAL_ROWS, PIXELS=W*H };
const char *const display_names[DISPLAY_COUNT]={
    "crt.png","quantized.png","bayer.png","floyd.png","ascii.png","ascii.txt","crt.rgb"
};

static bool png(const char *path,const uint8_t *data,bool color) {
    png_image image={.version=PNG_IMAGE_VERSION,.width=W,.height=H,
                     .format=color ? PNG_FORMAT_RGB : PNG_FORMAT_GRAY};
    if (png_image_write_to_file(&image,path,0,data,0,NULL)) return true;
    fprintf(stderr,"%s: %s\n",path,image.message);
    return false;
}

static bool movie(const char *path,const dg_pal_line *lines,size_t count,
                  size_t samples,double exposure,double decay,uint8_t *pixels) {
    if (samples<DG_PAL_FIELD) return false;
    dg_crt *crt=dg_crt_create(exposure,decay);
    if (!crt) return false;
    FILE *f=fopen(path,"wb");
    bool ok=f!=NULL;
    size_t next=0;
    for (size_t n=1;ok && n<=samples/DG_PAL_FIELD;++n) {
        size_t first=next;
        while (next<count && lines[next].start<n*DG_PAL_FIELD) ++next;
        ok=dg_crt_field(crt,lines+first,next-first,pixels) &&
            fwrite(pixels,1,DG_CRT_BYTES,f)==DG_CRT_BYTES;
    }
    if (f && fclose(f)!=0) ok=false;
    dg_crt_destroy(crt);
    return ok;
}

static bool ascii(const char *text,const char *image,const double *gray,uint8_t *out) {
    FILE *f=fopen(text,"w");
    if (!f) { perror(text); return false; }
    for (int y=0;y<H;y+=16) {
        for (int x=0;x<W;x+=8) {
            uint8_t mask[8];
            fputc(dg_ascii(gray+y*W+x,W,mask),f);
            for (int j=0;j<16;++j) for (int i=0;i<8;++i)
                out[(y+j)*W+x+i]=(mask[j/2] & (128>>i)) ? 255 : 0;
        }
        fputc('\n',f);
    }
    bool ok=!ferror(f);
    return fclose(f)==0 && ok && png(image,out,false);
}

bool display(char paths[][4096],const dg_pal_line *frame,const dg_pal_line *lines,
             size_t count,size_t samples,double ms,double decay,bool video) {
    uint8_t *pixels=malloc(3*PIXELS);
    double *gray=malloc(PIXELS*sizeof(double));
    bool ok=false;
    if (!pixels || !gray) goto done;
    if (video && !movie(paths[CRT_VIDEO],lines,count,samples,ms*.001,decay*.001,pixels))
        goto done;
    if ((!video || samples%DG_PAL_FIELD) &&
        !dg_crt_snapshot(lines,count,samples,ms*.001,decay*.001,pixels)) goto done;
    if (!png(paths[CRT],pixels,true)) goto done;
    // The other previews use the last woven frame in code space.
    for (int y=0;y<H;++y) {
        double row[W*3]={0};
        for (int x=0;x<DG_PAL_WIDTH;++x) {
            const uint8_t *p=frame[y].rgb+3*x;
            int a=x*8,b=a+8;
            for (int j=a/13;j<=(b-1)/13;++j) {
                double w=(fmin(b,(j+1)*13)-fmax(a,j*13))/13;
                for (int c=0;c<3;++c) row[j*3+c]+=w*(p[c]/255.);
            }
        }
        for (int x=0;x<W;++x)
            gray[y*W+x]=.299*row[3*x]+.587*row[3*x+1]+.114*row[3*x+2];
    }
    ok=dg_quantize(gray,pixels,W,H,4,DG_QUANTIZE) && png(paths[QUANTIZED],pixels,false)
        && dg_quantize(gray,pixels,W,H,2,DG_BAYER) && png(paths[BAYER],pixels,false)
        && dg_quantize(gray,pixels,W,H,2,DG_FLOYD_STEINBERG) && png(paths[FLOYD],pixels,false)
        && ascii(paths[TEXT],paths[ASCII],gray,pixels);
done:
    free(gray);
    free(pixels);
    return ok;
}
