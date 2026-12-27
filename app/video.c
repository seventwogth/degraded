#include "source.h"
#include "pal625.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Direct RGB24 uses one 25p image per pair or one 50p image per field. The lens path
// accumulates light over a separate shutter interval for each PAL field.
enum { ROWS=CCD_ROWS, SITES=CCD_COLS, FRAME=625*DG_PAL_H };

typedef struct {
    double rgb[DG_PAL_RGB],luma[DG_PAL_WIDTH];
} detail_line;

typedef struct {
    double linear[256],exposure;
    camera_field *record;
    sensor_plane charge;
    double halo[ROWS][SITES],column[SITES];
    lens *optics;
    sensor_plane *light;
    const camera_settings *settings;
    uint32_t noise_state,drift_state;
    double brightness,warmth,gain[3],bias[SITES],line_bias;
    detail_line lines[3];
} camera;

// Independent clocks for manufacturing variation, field drift and readout.
// The sum of three ten-bit uniforms has unit variance after scaling.
static uint32_t scramble(uint32_t x) {
    x^=x>>16; x*=0x7feb352du;
    x^=x>>15; x*=0x846ca68bu;
    return x^(x>>16);
}

static double deviate(uint32_t bits) {
    return ((bits&1023)+((bits>>10)&1023)+((bits>>20)&1023)-1534.5)/512;
}

static double draw(uint32_t *state) {
    *state+=0x9e3779b9u;
    return deviate(scramble(*state));
}

static void field_gain(camera *cam) {
    double drift=cam->settings->drift;
    if (!drift) {
        for (int c=0;c<3;++c) cam->gain[c]=cam->exposure;
        return;
    }
    // Mean-reverting errors in amplifier gain and red/blue balance.
    // 20 ms steps, correlation times around 0.24 and 0.8 seconds.
    cam->brightness=.92*cam->brightness+.39191836*draw(&cam->drift_state);
    cam->warmth=.975*cam->warmth+.22220486*draw(&cam->drift_state);
    for (int c=0;c<3;++c) {
        double stops=.068*cam->brightness+(1-c)*.092*cam->warmth;
        cam->gain[c]=cam->exposure*exp2(drift*stops);
    }
}

static void camera_destroy(camera *cam) {
    if (!cam) return;
    lens_destroy(cam->optics);
    free(cam->light);
    free(cam);
}

static camera *camera_create(unsigned width,unsigned height,const camera_settings *s) {
    camera *cam=calloc(1,sizeof(*cam));
    if (!cam) return NULL;
    cam->settings=s;
    cam->noise_state=scramble(s->camera_seed^0xb6387995u);
    cam->drift_state=scramble(s->camera_seed^0x4f3bd9e1u);
    if (s->sensor_noise) for (unsigned x=0;x<SITES;++x)
        cam->bias[x]=.00065*deviate(scramble(s->device_seed^0xba1449c3u^x));
    if (s->lens) {
        cam->optics=lens_create(width,height,s);
        cam->light=malloc(sizeof(*cam->light));
        if (!cam->optics || !cam->light) { camera_destroy(cam); return NULL; }
    } else for (int i=0;i<256;++i) cam->linear[i]=pow(i/255.,2.2);
    return cam;
}

// Overlap of a source pixel with a sensor aperture, in units of the
// aperture area along one axis. Scale coordinates by the sensor count
// so that a 768x576 source keeps the original horizontal weights exactly.
static double overlap(double start,double span,size_t pixel,int count) {
    double a=(double)pixel*count;
    return (fmin(start+span,a+count)-fmax(start,a))/span;
}

// Treat each decoded pixel as a patch of constant linear irradiance.
// Centre a 4:3 window on the original square pixels, including fractional
// edges. No intermediate PAL-size raster or rounding back to RGB8.
static void integrate(camera *cam,const uint8_t *pixels,size_t width,size_t height) {
    double w=fmin(width,height*4./3),h=fmin(height,width*.75);
    double left=(width-w)*.5*SITES,top=(height-h)*.5*ROWS;
    for (int y=0;y<ROWS;++y) {
        double sy=top+y*h;
        for (int x=0;x<SITES;++x) {
            double sx=left+x*w;
            double *p=cam->charge[y][x];
            p[0]=p[1]=p[2]=0;
            for (size_t i=(size_t)(sy/ROWS);i<height && (double)i*ROWS<sy+h;++i) {
                const uint8_t *line=pixels+3*i*width;
                double wy=overlap(sy,h,i,ROWS);
                for (size_t j=(size_t)(sx/SITES);j<width && (double)j*SITES<sx+w;++j) {
                    double weight=wy*overlap(sx,w,j,SITES);
                    for (int c=0;c<3;++c) p[c]+=weight*cam->linear[line[3*j+c]];
                }
            }
        }
    }
}

// Symmetric exponential scatter in the lens. Unit response to a flat field.
static void diffuse(double *line,int n) {
    double tail[ROWS];
    tail[n-1]=line[n-1];
    for (int i=n-2;i>=0;--i) tail[i]=.86*tail[i+1]+.14*line[i];
    double lead=line[0];
    for (int i=0;i<n;++i) {
        lead=.86*lead+.14*line[i];
        line[i]=.5*(lead+tail[i]);
    }
}

static void readout(camera *cam,const camera_settings *s) {
    double sum=0;
    for (int x=0;x<SITES;++x) cam->column[x]=0;
    for (int y=0;y<ROWS;++y) {
        for (int x=0;x<SITES;++x) {
            const double *p=cam->charge[y][x];
            double light=.299*p[0]+.587*p[1]+.114*p[2];
            sum+=light;
            if (cam->record && light>cam->record->peak) cam->record->peak=light;
            // Estimate excess illumination from highlights in a clipped source.
            double hot=fmax(0,(light-.70)/.30);
            double excess=hot>1 ? 2*hot-1 : hot*hot;
            cam->column[x]+=s->smear*excess/(.10*ROWS);
            if (!cam->optics) cam->halo[y][x]=light+2*hot*hot;
        }
        if (!cam->optics) diffuse(cam->halo[y],SITES);
    }
    if (!cam->optics) for (int x=0;x<SITES;++x) {
        double column[ROWS];
        for (int y=0;y<ROWS;++y) column[y]=cam->halo[y][x];
        diffuse(column,ROWS);
        for (int y=0;y<ROWS;++y) cam->halo[y][x]=column[y];
    }
    if (cam->record) {
        cam->record->charge=sum/(ROWS*SITES);
        for (int x=0;x<SITES;++x)
            cam->record->smear=fmax(cam->record->smear,cam->column[x]);
    }
    // One-pole metering with faster closing than opening. Update in stops.
    if (s->gain) { cam->exposure=s->gain; return; }
    double target=fmin(2.5,fmax(.55,.18/(.02+sum/(ROWS*SITES))));
    if (!cam->exposure) cam->exposure=target;
    double tau=target<cam->exposure ? .12 : .42;
    cam->exposure*=pow(target/cam->exposure,1-exp(-(cam->optics ? .02 : .04)/tau));
}

static void scan_raw(camera *cam,int y,double *rgb) {
    double row[3*SITES];
    if (y<2) field_gain(cam);
    double noise=cam->settings->sensor_noise;
    if (noise) cam->line_bias=.72*cam->line_bias+.0008*draw(&cam->noise_state);
    const double tint[3]={1,.65,.95};
    // Hold the charge at each sampled row's centre. Keep field exposure,
    // drift and read noise on their original clocks.
    int rows=cam->optics ? (int)cam->settings->source_height : 0;
    int selected=rows ? row_center(row_center(y,ROWS,rows),rows,ROWS) : y;
    int next=y+1<ROWS ? y+1 : y;
    for (int x=0;x<SITES;++x) {
        double flare=.045*(cam->halo[y][x]+cam->halo[next][x]);
        double bias=0,response=1;
        if (noise) {
            uint32_t site=scramble((uint32_t)(selected*SITES+x)+scramble(cam->settings->device_seed));
            // Fixed sensitivity and occasional hot sites stay on the sensor.
            response+=noise*.014*deviate(site);
            bias=cam->bias[x]+cam->line_bias+((site&32767)==0 ? .12 : 0);
        }
        for (int c=0;c<3;++c) {
            double light=cam->charge[selected][x][c];
            if (!rows) light=.5*(light+cam->charge[next][x][c]);
            // Optical scatter is already included in the lens projection.
            double image=cam->optics ? light : .91*light+flare;
            double charge=image+tint[c]*cam->column[x];
            if (noise) {
                // Approximate shot and read noise by adding their variances
                // before the amplifier, knee and gamma. Unit white ~1600 e-.
                double sigma=sqrt(charge/1600+.0035*.0035);
                charge=fmax(0,charge*response+noise*(bias+sigma*draw(&cam->noise_state)));
            }
            double v=cam->gain[c]*charge;
            if (v>.70) v=1-.30*exp((.70-v)/.30);
            row[3*x+c]=pow(v,1/2.2);
        }
    }
    for (int x=0;x<DG_PAL_WIDTH;++x) {
        double pos=fmax(0,(x+.5)*SITES/DG_PAL_WIDTH-.5);
        int a=(int)pos,b=a+1<SITES ? a+1 : a;
        for (int c=0;c<3;++c)
            rgb[3*x+c]=row[3*a+c]+(pos-a)*(row[3*b+c]-row[3*a+c]);
    }
}

static void read_detail(camera *cam,int y) {
    detail_line *line=&cam->lines[y/2%3];
    scan_raw(cam,y,line->rgb);
    for (int x=0;x<DG_PAL_WIDTH;++x) {
        const double *p=line->rgb+3*x;
        line->luma[x]=.299*p[0]+.587*p[1]+.114*p[2];
    }
}

// Soft coring on each axis keeps low-level read noise out of the detail path.
static double core(double d) {
    const double threshold=.012;
    return d>threshold ? d-threshold : d < -threshold ? d+threshold : 0;
}

// Scan in field order. Look ahead by one line of the SAME exposure, never
// across a field boundary. Each row draws sensor noise exactly once.
static void scan(camera *cam,int y,double *rgb) {
    const camera_settings *s=cam->settings;
    if (!s->detail_h && !s->detail_v) {
        scan_raw(cam,y,rgb);
        return;
    }
    int i=y/2%3;
    if (y<2) read_detail(cam,y);
    if (y+2<ROWS) read_detail(cam,y+2);
    const detail_line *line=&cam->lines[i];
    const double *mid=line->luma;
    const double *up=y<2 ? mid : cam->lines[(i+2)%3].luma;
    const double *down=y+2>=ROWS ? mid : cam->lines[(i+1)%3].luma;
    int r=s->detail_radius ? (int)s->detail_radius : 5;
    for (int x=0;x<DG_PAL_WIDTH;++x) {
        int a=x<r ? 0 : x-r, b=x+r<DG_PAL_WIDTH ? x+r : DG_PAL_WIDTH-1;
        double h=mid[x]-.5*(mid[a]+mid[b]);
        double v=mid[x]-.5*(up[x]+down[x]);
        double d=s->detail_h*core(h)+s->detail_v*core(v);
        // Limit both lobes. A common R'G'B' offset preserves U and V.
        const double *p=line->rgb+3*x;
        double lo=-.12,hi=.12;
        for (int c=0;c<3;++c) {
            if (-p[c]>lo) lo=-p[c];
            if (1-p[c]<hi) hi=1-p[c];
        }
        d=d<lo ? lo : d>hi ? hi : d;
        for (int c=0;c<3;++c) rgb[3*x+c]=p[c]+d;
    }
}

static void accumulate(camera *cam,double weight) {
    for (int y=0;y<ROWS;++y) for (int x=0;x<SITES;++x)
        for (int c=0;c<3;++c) cam->charge[y][x][c]+=weight*(*cam->light)[y][x][c];
}

double *camera_photo(const uint8_t *pixels,unsigned width,unsigned height,const camera_settings *s) {
    camera *cam=camera_create(width,height,s);
    if (!cam) return NULL;
    if (s->lens) {
        if (!lens_project(cam->optics,pixels,*cam->light)) { camera_destroy(cam); return NULL; }
        accumulate(cam,s->shutter_ms/20);
    } else integrate(cam,pixels,width,height);
    readout(cam,s);
    int frames=photo_frames(s);
    double *photo=malloc(sizeof(double)*frames*ROWS*DG_PAL_RGB);
    if (photo) for (int f=0;f<frames;++f) for (int parity=0;parity<2;++parity)
        for (int y=parity;y<ROWS;y+=2)
            scan(cam,y,photo+(f*ROWS+y)*DG_PAL_RGB);
    camera_destroy(cam);
    return photo;
}

typedef struct {
    FILE *file;
    size_t bytes;
    uint8_t *pixels;
    uintmax_t next,count;
    FILE *depth_file,*track;
    uint8_t *depth;
    size_t depth_bytes;
} sequence;

static void close_sequence(sequence *seq) {
    if (seq->file) fclose(seq->file);
    if (seq->depth_file) fclose(seq->depth_file);
    if (seq->track) fclose(seq->track);
    free(seq->pixels);
    free(seq->depth);
}

static bool sequence_length(FILE *f,size_t stride,uintmax_t *count) {
#ifdef _WIN32
    if (_fseeki64(f,0,SEEK_END)) return false;
    int64_t bytes=_ftelli64(f);
#else
    if (fseek(f,0,SEEK_END)) return false;
    long bytes=ftell(f);
#endif
    if (bytes<=0 || (uintmax_t)bytes%stride || fseek(f,0,SEEK_SET)) return false;
    *count=(uintmax_t)bytes/stride;
    return true;
}

static bool open_depth(sequence *seq,const camera_settings *s) {
    uintmax_t count;
    seq->depth_file=fopen(s->depth,"rb");
    if (!seq->depth_file || !sequence_length(seq->depth_file,seq->depth_bytes,&count) ||
        count!=seq->count) {
        fprintf(stderr,"%s: expected one uint16 depth plane per input frame\n",s->depth);
        return false;
    }
    if (s->focus_track) {
        seq->track=fopen(s->focus_track,"r");
        if (!seq->track) { perror(s->focus_track); return false; }
    }
    seq->depth=malloc(seq->depth_bytes);
    return seq->depth!=NULL;
}

// A frame emits constant radiance until the next one. Project it only
// once even if two shutter windows overlap the same source interval.
bool write_camera_log(const char *path,const camera_settings *s) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool ok=fputs("field,first_frame,last_frame,start_ms,end_ms,readout_ms,first_line_pts_ms,"
                  "gain,gain_r,gain_g,gain_b,charge,peak_charge,peak_smear,mean_code,input,optics\n",f)>=0;
    for (size_t i=0;ok && i<s->log->count;++i) {
        const camera_field *r=&s->log->fields[i];
        // Global transfer at shutter close. PAL PTS is relative to the
        // first captured field, independent of offline processing latency.
        ok=fprintf(f,"%"PRIu64",%"PRIu64",%"PRIu64",%.12g,%.12g,%.12g,%.12g,%.12g,%.12g,%.12g,%.12g,"
                   "%.12g,%.12g,%.12g,%.12g,%s,%s\n",(uint64_t)i,(uint64_t)r->first,(uint64_t)r->last,r->start_ms,r->end_ms,
                   r->end_ms,r->read_ms,r->meter,r->gain[0],r->gain[1],r->gain[2],
                   r->charge,r->peak,r->smear,r->code,s->linear ? "linear" : "rgb24_gamma22",
                   s->sensor_only ? "off" : s->projected ? "projected" : s->depth ? "depth" : "lens")>=0;
    }
    return fclose(f)==0 && ok;
}

static bool field_exposure(camera *cam,sequence *seq,size_t field,const camera_settings *s) {
    double start=field*s->fps/50;
    double end=s->shutter_ms==20 ? (field+1)*s->fps/50 : start+s->shutter_ms*s->fps/1000;
    if (s->log) {
        cam->record=&s->log->fields[field];
        cam->record->start_ms=field*20.;
        cam->record->end_ms=field*20.+s->shutter_ms;
        cam->record->first=(size_t)start;
    }
    // Start with a settled sensor. Retain charge across fields, never noise
    // from the downstream readout. A static light keeps its original level.
    double lag=field ? s->lag : 0;
    if (lag) {
        for (int y=0;y<ROWS;++y) for (int x=0;x<SITES;++x)
            for (int c=0;c<3;++c) cam->charge[y][x][c]*=lag;
    } else memset(cam->charge,0,sizeof(cam->charge));
    for (uintmax_t i=(uintmax_t)start;i<seq->count && i<end;++i) {
        if (i>=seq->next) {
            double focus=s->focus_m;
            while (seq->next<=i) {
                if (fread(seq->pixels,1,seq->bytes,seq->file)!=seq->bytes) return false;
                if (seq->depth && fread(seq->depth,seq->depth_bytes,1,seq->depth_file)!=1) return false;
                if (seq->track && (fscanf(seq->track,"%lf",&focus)!=1 ||
                                   !(focus>=.1 && focus<=10000))) {
                    fprintf(stderr,"Invalid focus at input frame %ju\n",seq->next);
                    return false;
                }
                ++seq->next;
            }
            bool ok=seq->depth ?
                lens_project_depth(cam->optics,seq->pixels,seq->depth,focus,*cam->light) :
                lens_project(cam->optics,seq->pixels,*cam->light);
            if (!ok) {
                fputs("Invalid scene radiance: expected finite, nonnegative RGB samples.\n",stderr);
                return false;
            }
        }
        if (cam->record) cam->record->last=(size_t)i;
        double overlap_frames=fmin(end,i+1)-fmax(start,i);
        accumulate(cam,(1-lag)*overlap_frames*50/s->fps);
    }
    readout(cam,s);
    if (cam->record) cam->record->meter=cam->exposure;
    return true;
}

double *video625(const char *path,unsigned width,unsigned height,const camera_settings *s,
                 unsigned max_frames,size_t *length,const dg_clock *carrier) {
    size_t stride=s->linear ? 12 : 3;
    if (!width || !height || height>SIZE_MAX/stride/width) return NULL;
    sequence seq={.bytes=stride*width*height,.file=fopen(path,"rb")};
    if (!seq.file) { perror(path); return NULL; }
    if (!sequence_length(seq.file,seq.bytes,&seq.count)) {
        fprintf(stderr,"%s: expected whole %ux%u %s frames\n",path,width,height,s->linear ? "RGB float32" : "RGB24");
        fclose(seq.file);
        return NULL;
    }
    double frames=floor(seq.count*25./s->fps+1e-9);
    if (max_frames && frames>max_frames) frames=max_frames;
    if (frames<1 || frames>SIZE_MAX/FRAME/sizeof(double)) {
        fputs("Expected at least one complete PAL frame (40 ms).\n",stderr);
        fclose(seq.file);
        return NULL;
    }
    *length=(size_t)frames*FRAME;
    seq.depth_bytes=(size_t)width*height*2;
    if (s->depth && !open_depth(&seq,s)) { close_sequence(&seq); return NULL; }
    if (s->log) {
        s->log->count=*length/DG_PAL_FIELD;
        s->log->fields=calloc(s->log->count,sizeof(camera_field));
        if (!s->log->fields) { close_sequence(&seq); return NULL; }
    }
    dg_pal_encoder *enc=dg_pal_encoder_create();
    if (enc && carrier) pal625_carrier(enc,carrier);
    camera *cam=s->camcorder ? camera_create(width,height,s) : NULL;
    seq.pixels=malloc(seq.bytes);
    double *signal=enc && seq.pixels && (!s->camcorder || cam) ? malloc(*length*sizeof(*signal)) : NULL;
    for (size_t start=0;signal && start<*length;start+=FRAME) {
        if (!s->lens) {
            if (fread(seq.pixels,1,seq.bytes,seq.file)!=seq.bytes) goto error;
            if (cam) {
                integrate(cam,seq.pixels,width,height);
                readout(cam,s);
            }
        }
        for (size_t n=start;n<start+FRAME;n+=DG_PAL_H) {
            double rgb[DG_PAL_RGB];
            int row=dg_pal625_row(n/DG_PAL_H);
            // Rows 0 and 1 begin the first and second active fields.
            if (!cam && s->fps==50 && row==1 &&
                fread(seq.pixels,1,seq.bytes,seq.file)!=seq.bytes) goto error;
            if (s->lens && (row==0 || row==1) &&
                !field_exposure(cam,&seq,2*(start/FRAME)+row,s)) goto error;
            if (row>=0) {
                if (cam) scan(cam,row,rgb);
                else image_row(seq.pixels,width,height,source_row(row),rgb);
                if (s->log) {
                    camera_field *r=cam->record;
                    if (row<2) {
                        // PAL timeline, first active row of this exposure.
                        r->read_ms=n/(DG_PAL_RATE/1000.);
                        memcpy(r->gain,cam->gain,sizeof r->gain);
                    }
                    double sum=0;
                    for (int i=0;i<DG_PAL_RGB;i+=3)
                        sum+=.299*rgb[i]+.587*rgb[i+1]+.114*rgb[i+2];
                    r->code+=sum/(DG_PAL_WIDTH*(ROWS/2));
                }
            }
            dg_pal625_encode(enc,n/DG_PAL_H,row<0 ? NULL : rgb,signal+n);
            for (int i=0;i<DG_PAL_H;++i) signal[n+i]=(float)signal[n+i];
        }
    }
    goto done;
error:
    free(signal);
    signal=NULL;
done:
    camera_destroy(cam);
    dg_pal_encoder_destroy(enc);
    close_sequence(&seq);
    return signal;
}
