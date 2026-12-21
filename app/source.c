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

void image_row(const uint8_t *data,unsigned width,unsigned height,int row,double *rgb) {
    double w=width,h=height;
    double cw=fmin(w,h*4/3), ch=fmin(h,w*3/4);
    sample_point y=sample_at(height,ch,row,DEMO_LINES);
    const uint8_t *a=data+3*y.a*width,*b=data+3*y.b*width;
    for (int j=0;j<DG_PAL_WIDTH;++j) {
        sample_point x=sample_at(width,cw,j,DG_PAL_WIDTH);
        for (int c=0;c<3;++c) {
            size_t l=3*x.a+c,r=3*x.b+c;
            rgb[3*j+c]=interpolate(x,y,a[l],a[r],b[l],b[r])/255;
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
            if (data) image_row(data,image.width,image.height,row,rgb);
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

// The fixed image is sampled once for all fields.
static double *photo625(const char *path,const camera_settings *settings) {
    png_image image={.version=PNG_IMAGE_VERSION};
    uint8_t *data=read_png(path,&image);
    if (!data) return NULL;
    if (settings->camcorder) {
        double *photo=camera_photo(data,image.width,image.height,settings);
        free(data);
        return photo;
    }
    double *photo=malloc(DEMO_LINES*DG_PAL_RGB*sizeof(double));
    for (int j=0;photo && j<DEMO_LINES;++j)
        image_row(data,image.width,image.height,j,photo+j*DG_PAL_RGB);
    free(data);
    return photo;
}

static bool title_pixel(int x,int y) {
    // PAL 03. Five columns per glyph, most significant bit on the left.
    static const unsigned letters[][7]={
        {30,17,17,30,16,16,16},{14,17,17,31,17,17,17},{16,16,16,16,16,16,31},
        {0},{14,17,19,21,25,17,14},{30,1,1,14,1,1,30}
    };
    if (x<96 || x>=96+36*10 || y<64 || y>=64+7*6) return false;
    int i=(x-96)/10;
    return (letters[i/6][(y-64)/6] & (32u>>(i%6)))!=0;
}

static void motion_row(int y,int tick,bool title,double *rgb) {
    // 16 samples per 20 ms. The background, scales and title stay fixed.
    for (int x=0;x<DG_PAL_WIDTH;++x) {
        double *p=rgb+3*x;
        double u=(x+.5)*8/13, v=y+.5;
        double g=(fmod(u,48)<1 || y%48==0) ? .065 : 0;
        p[0]=.055+g; p[1]=.105+.08*u/768+g; p[2]=.18+.09*u/768+g;
        double d=hypot(u-487,v-259);
        if (d<177 && (v<260 || fmod(v-260,16)>1+(v-260)/14)) {
            double h=(v-82)/354;
            p[0]=.98-.25*h; p[1]=.79-.6*h; p[2]=.32+.12*h;
        }
        if (fabs(d-195)<1 || (x>=72 && x<1176 && (y==42 || y==533)) ||
            ((x==72 || x==1175) && y>=42 && y<534))
            p[0]=p[1]=p[2]=.65;
        if (y>=459 && y<512 && x>=96 && x<1152) {
            if (x<624) {
                unsigned bar=(x-96)/66;
                p[0]=bar&2 ? .1 : .84;
                p[1]=bar&4 ? .1 : .84;
                p[2]=bar&1 ? .1 : .84;
            } else {
                double t=(x-624)/528.;
                double val=y<485 ? t : .5+.34*sin(2*3.141592653589793*55*t*t);
                p[0]=p[1]=p[2]=val;
            }
        }
        if (y>=128 && y<432 && abs(x-(190+y+16*tick))<16)
            p[0]=p[1]=p[2]=.97;
        if (title && title_pixel(x,y)) p[0]=p[1]=p[2]=.95;
    }
}

// A clipped photograph has no radiometric scale. Estimate excess light
// from the brightest neutral highlights, then apply the static CCD column
// model before PAL encoding. Gain is artistic, not a device specification.
static void ccd_columns(double *photo,double gain) {
    double light[DG_PAL_WIDTH]={0};
    for (int y=0;y<DEMO_LINES;++y) for (int x=0;x<DG_PAL_WIDTH;++x) {
        double *p=photo+y*DG_PAL_RGB+3*x;
        double white=fmin(p[0],fmin(p[1],p[2]));
        double peak=fmax(0,(white-.86)/.14);
        light[x]+=peak*peak;
    }
    const double tint[]={1,.55,.92};
    for (int y=0;y<DEMO_LINES;++y) for (int x=0;x<DG_PAL_WIDTH;++x) {
        double leak=gain*light[x]/(.1*DEMO_LINES);
        if (!leak) continue;
        double *p=photo+y*DG_PAL_RGB+3*x;
        for (int c=0;c<3;++c)
            p[c]=pow(fmin(1,pow(p[c],2.2)+leak*tint[c]),1/2.2);
    }
}

double *generate625(scene625 scene,bool title,const char *path,const camera_settings *settings) {
    double *photo=path ? photo625(path,settings) : NULL;
    if (path && !photo) return NULL;
    if (photo && !settings->camcorder && settings->smear) ccd_columns(photo,settings->smear);
    dg_pal_encoder *encoder=dg_pal_encoder_create();
    double *signal=encoder ? malloc(sizeof(double)*DG_PAL_H*DG_PAL_CYCLE) : NULL;
    for (int i=0;signal && i<DG_PAL_CYCLE;++i) {
        double rgb[DG_PAL_RGB];
        int row=dg_pal625_row(i);
        const double *input=NULL;
        if (row>=0 && scene!=SCENE_BLACK) {
            if (photo) {
                int frame=(i/625)%photo_frames(settings);
                int index=settings->camcorder ? frame*DG_PAL_ROWS+row : source_row(row);
                input=photo+index*DG_PAL_RGB;
            }
            else {
                int tick=2*(i/625)+(scene==SCENE_50I ? row%2 : 0);
                motion_row(row,tick,title,rgb);
                input=rgb;
            }
        }
        double *out=signal+i*DG_PAL_H;
        dg_pal625_encode(encoder,i,input,out);
        for (int j=0;j<DG_PAL_H;++j) out[j]=(float)out[j];
    }
    free(photo);
    dg_pal_encoder_destroy(encoder);
    return signal;
}
