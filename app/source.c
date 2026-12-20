#include "source.h"

#include <float.h>
#include <math.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(float)==4 && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128,
               "PAL-01 files need IEEE binary32");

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
    bool ok=true;
    for (size_t i=0;i<count;++i) {
        float v=(float)samples[i];
        uint32_t bits;
        memcpy(&bits,&v,sizeof bits);
        uint8_t b[4]={(uint8_t)bits,(uint8_t)(bits>>8),(uint8_t)(bits>>16),(uint8_t)(bits>>24)};
        if (fwrite(b,1,4,file)!=4) { ok=false; break; }
    }
    return fclose(file)==0 && ok;
}

bool write_png(const char *path,const dg_pal_line *lines,size_t height) {
    // RGB8 row stride skips the metadata between consecutive decoded lines.
    png_image image={.version=PNG_IMAGE_VERSION,.width=DG_PAL_WIDTH,
                     .height=(png_uint_32)height,.format=PNG_FORMAT_RGB};
    if (!png_image_write_to_file(&image,path,0,lines[0].rgb,(png_int_32)sizeof(*lines),NULL)) {
        fprintf(stderr,"%s: %s\n",path,image.message);
        return false;
    }
    return true;
}

static uint8_t *read_png(const char *path,png_image *image) {
    if (!png_image_begin_read_from_file(image,path)) goto error;
    image->format=PNG_FORMAT_RGB;
    if (image->width>INT32_MAX/3 || image->height>SIZE_MAX/3/image->width) {
        fprintf(stderr,"%s: image too large\n",path);
        png_image_free(image);
        return NULL;
    }
    uint8_t *data=malloc(PNG_IMAGE_SIZE(*image));
    if (!data) { png_image_free(image); return NULL; }
    png_color black={0};
    if (png_image_finish_read(image,&black,data,0,NULL)) return data;
    free(data);
error:
    fprintf(stderr,"%s: %s\n",path,image->message);
    png_image_free(image);
    return NULL;
}

static void image_row(const png_image *img,const uint8_t *data,unsigned row,double *rgb) {
    // Centre-crop to 4:3 before sampling the non-square PAL-01 grid.
    double w=img->width,h=img->height;
    double cw=fmin(w,h*4/3), ch=fmin(h,w*3/4);
    double y=(h-ch)/2+(row+0.5)*ch/DEMO_LINES-0.5;
    y=fmin(h-1,fmax(0,y));
    size_t top=(size_t)y, bottom=top+1<img->height ? top+1 : top;
    double fy=y-top;
    for (int j=0;j<DG_PAL_WIDTH;++j) {
        double x=(w-cw)/2+(j+0.5)*cw/DG_PAL_WIDTH-0.5;
        x=fmin(w-1,fmax(0,x));
        size_t left=(size_t)x, right=left+1<img->width ? left+1 : left;
        double fx=x-left;
        for (int c=0;c<3;++c) {
            const uint8_t *a=data+3*top*img->width+c,*b=data+3*bottom*img->width+c;
            double v0=(1-fx)*a[3*left]+fx*a[3*right];
            double v1=(1-fx)*b[3*left]+fx*b[3*right];
            rgb[3*j+c]=((1-fy)*v0+fy*v1)/255;
        }
    }
}

static void pattern(unsigned row,double *rgb) {
    for (int j=0;j<DG_PAL_WIDTH;++j) {
        if (row<DEMO_LINES/2) {
            unsigned bar=(unsigned)j/(DG_PAL_WIDTH/8);
            rgb[3*j]  =bar&2 ? 0 : 0.75;
            rgb[3*j+1]=bar&4 ? 0 : 0.75;
            rgb[3*j+2]=bar&1 ? 0 : 0.75;
        } else {
            double t=(double)j/DG_PAL_RATE;
            double phase=6.283185307179586*(1e6*t+2e6*t*t*DG_PAL_RATE/DG_PAL_WIDTH);
            rgb[3*j]=rgb[3*j+1]=rgb[3*j+2]=0.5+0.35*sin(phase);
        }
    }
}

double *generate(const char *image_path,unsigned drop_first,unsigned drop_count) {
    png_image image={.version=PNG_IMAGE_VERSION};
    uint8_t *data=image_path ? read_png(image_path,&image) : NULL;
    if (image_path && !data) return NULL;
    double *signal=malloc(sizeof(double)*DG_PAL_H*DEMO_LINES);
    dg_pal_encoder *encoder=dg_pal_encoder_create();
    if (encoder && signal) {
        double rgb[DG_PAL_RGB];
        for (unsigned row=0;row<DEMO_LINES;++row) {
            if (data) image_row(&image,data,row,rgb);
            else pattern(row,rgb);
            bool burst=row<drop_first || row>=drop_first+drop_count;
            double *out=signal+row*DG_PAL_H;
            dg_pal_encode(encoder,row,burst,rgb,out);
            // Share the same float32 boundary as a second run from cvbs.f32.
            for (int i=0;i<DG_PAL_H;++i) out[i]=(float)out[i];
        }
    } else {
        free(signal);
        signal=NULL;
    }
    dg_pal_encoder_destroy(encoder);
    free(data);
    return signal;
}
