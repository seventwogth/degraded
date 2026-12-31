#include "degraded/signal.h"
#include "degraded/vhs.h"
#include "scope.h"
#include "display.h"
#include "source.h"
#include "samples.h"
#include "sampling_clock.h"
#include "degraded/bridge.h"
#include "pal_channel.h"
#include "frontend.h"
#include "raster.h"

#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef struct {
    const char *clip;
    size_t from,start,count;
    double peak;
} vhs_edit;

typedef struct { size_t begin,end; } interval;

typedef struct {
    const char *out, *input, *image, *vhs_save, *raster;
    unsigned block, drop_first, drop_count, width, height, frames;
    uint32_t seed;
    double echo,noise,channel_c_pf,sync_r,sync_c_pf;
    dg_graph *channel;
    dg_node wire;
    bool loaded,no_title,preview,crt_video,flywheel,pll;
    double tx_ppm,adc_ppm,fsc_ppm,rx_ppm,v_ppm,colour_ppm;
    bool fsc_set,sinc,camera_log,typed,physical;
    double rise_ns,termination;
    const char *mix_path;
    bool mix_rgb, mix_control;
    double b_ppm,b_offset_ms;
    dg_mix_point *points;
    size_t point_count;
    interval omit_h,omit_v,omit_burst;
    camera_settings camera;
    double exposure,decay;
    scene625 scene;
    dg_vhs_options vhs;
    bool strict_record;
    vhs_edit *edits;
    size_t edit_count;
    bool tape_seed_set,camera_seed_set,sensor_controls,tracking_set;
} options;

static void usage(FILE *f) {
    fputs("degraded [--image input.png | --input cvbs.f32] [--out DIR]\n"
          "         [--physical [--rise-ns NS] [--termination-ohm R]] (PAL-03, defaults 200 ns, 75 ohms)\n"
          "         [--typed-channel] [--loaded] [--echo GAIN] [--noise PEAK_V] [--seed N]\n"
          "         [--channel-c-pf PF] [--sync-r OHMS] [--sync-c-pf PF]\n"
          "         [--block N] [--drop-burst FIRST COUNT] (photo or active rows per PAL video field)\n"
          "         [--pal03 black|50i|25p|image|video|replay|tape] [--no-title]\n"
          "         [--cvbs sine HZ PEAK_V] [--cvbs noise PEAK_V SEED]\n"
          "         [--cvbs cut START_MS LENGTH_MS] [--cvbs window START_MS LENGTH_MS]\n"
          "         [--cvbs feedback DELAY_US GAIN] [--cvbs unsync START_MS LENGTH_MS]\n"
          "         [--pll] [--tx-ppm N] [--rx-ppm N] (PAL-03, -2000..2000, implies PLL)\n"
          "         [--resampler cubic|sinc] (PAL-03, default cubic, sinc on single source)\n"
          "         [--adc-ppm N] [--fsc-ppm N] (RX sample clock, TX carrier follows TX by default)\n"
          "         [--v-ppm N] [--colour-ppm N] (field +/-20000, colour +/-2000)\n"
          "         [--mix-b B.f32 | --mix-rgb B.rgb] [--b-ppm N] [--b-offset-ms MS]\n"
          "         [--mix-point MS B_GAIN] (repeat in time order, gain 0..1)\n"
          "         B: PAL CVBS at 24 MHz or RGB24 768x576 25p. Default A to B to A.\n"
          "         [--omit-h START_MS MS] [--omit-v START_MS MS] [--omit-burst START_MS MS]\n"
          "         [--display] [--crt-video] [--exposure-ms MS] [--decay-ms MS]\n"
          "         [--vhs sp|worn|tracking] [--tape-seed N] [--dropouts N] [--vhs-detect] [--compensate|--vhs-truth]\n"
          "         [--vhs-strict] (reject missing picture windows and unclassified samples)\n"
          "         [--vhs-save NEW.dgv] [--vhs-scar X_MM Y_MM RADIUS_MM] [--tracking-um -49..49]\n"
          "         [--chroma-2h] (VHS playback colour comb filter)\n"
          "         [--vhs-erase START_MS LENGTH_MS PEAK]\n"
          "         [--vhs-write CLIP.dgv FROM_MS START_MS LENGTH_MS PEAK]\n"
          "         [--instability 0..2] [--event-rate 0..12] [--flywheel]\n"
          "         [--camcorder] [--ccd-smear GAIN] (image or camcorder, 0..1)\n"
          "         [--raster-out FILE] (internal PAL field stream instead of diagnostic files)\n"
          "         [--frames N] (limit video to N complete PAL frames)\n"
          "         [--input-size WIDTH HEIGHT] (video)\n"
          "         [--camera-log] [--sensor-only] (video, sensor without optical blur)\n"
          "         [--lens [--focus-m M] [--f-number N] [--shutter-ms MS] [--gain G]]\n"
          "         [--depth FILE [--depth-near-m M] [--depth-far-m M] [--focus-track FILE]]\n"
          "         Depth: video with --lens, native uint16le inverse depth, focus in metres per frame.\n"
          "         [--source-height N] [--sensor-noise N] [--drift N] [--lag FRACTION]\n"
          "         [--detail-h G] [--detail-v G] [--detail-radius N] (lens, gains 0..1, radius 1..12)\n"
          "         [--camera-seed N] [--device-seed N]\n"
          "         [--input-fps FPS] [--linear-rgb [--projected]] (lens video or 50 fps direct RGB24)\n", f);
    fputs("Lens: image or video, includes camera. Defaults: focus 3 m, f/2, 20 ms, auto gain.\n"
          "      Sample 1248x256 before optics. --source-height 0 keeps native, 1..576 sets rows.\n"
          "      Noise and drift 0..3, lag 0..0.95.\n"
          "      Camera seed follows --seed. Device seed selects a fixed sensor pattern.\n"
          "      --linear-rgb reads interleaved nonnegative float32 LE, 1 = reference white.\n"
          "      --projected accepts 3D radiance with depth of field supplied by the renderer.\n"
          "CRT: --crt-video adds crt.rgb (768x576 RGB24, 50 fps) to --display.\n"
          "VHS: PAL-03 only. --seed sets player and channel noise.\n"
          "     --pal03 tape --input FILE.dgv reads saved tracks. Tape damage is stored.\n"
          "     Edits run in order on a loaded tape. Use --vhs-save NEW.dgv to keep them.\n"
          "     Peak is a relative field (0 unchanged, 3 full). Move clips by whole 40 ms frames.\n"
          "     --dropouts overrides tape damage (0..10 starts per field).\n"
          "     --vhs-detect uses noisy RF for colour AGC and reports events without concealment.\n"
          "     --instability enables transport faults and TV hold. Event rate is per second.\n"
          "     --flywheel keeps the receiver running through damaged sync on replay.\n"
          "PAL-03: 8 generated fields, image with --image, replay with --input.\n"
          "Video: RGB24 25p, default input 768x576. Direct image/video samples 1248x256.\n"
          "Camera: use --input-size for native RGB24 or --pal03 image --image file.png.\n"
          "         Centre crop to 4:3 and integrate in linear light on the sensor.\n"
          "Default: PAL-01 test pattern, 24 MHz, output in degraded-out/.\n"
          "CVBS: repeat in signal order after PAL-03 or VHS playback, before the channel.\n"
          "      Window bypasses all preceding stages outside the specified interval.\n"
          "      Enables --flywheel. Feedback delay up to 1 s, absolute gain below 1.\n"
          "Channel: optional 100 ohm RC before both branches (0 pF bypasses it).\n"
          "Sync: 620 ohms, 510 pF. --loaded connects the branch without a buffer.\n"
          "Echo delay: 1 us. Burst loss: generated input only, zero-based lines.\n", f);
}

static bool integer(const char *s,unsigned max,unsigned *result) {
    if (!*s || strspn(s,"0123456789")!=strlen(s)) return false;
    errno=0;
    unsigned long n=strtoul(s,NULL,10);
    if (errno || n>max) return false;
    *result=(unsigned)n;
    return true;
}

static bool number(const char *s,double *value) {
    char *end;
    errno=0;
    *value=strtod(s,&end);
    return !errno && end!=s && !*end && isfinite(*value);
}

static bool parse_seed(const char *arg,uint32_t *seed) {
    unsigned n;
    if (!integer(arg,UINT32_MAX,&n)) return false;
    *seed=n;
    return true;
}

static bool sample_time(const char *arg,size_t *sample) {
    double ms;
    if (!number(arg,&ms) || ms<0) return false;
    double n=round(ms*(DG_PAL_RATE/1000));
    if (n>=SIZE_MAX/sizeof(double)) return false;
    *sample=(size_t)n;
    return true;
}

// Wire the patch in argument order. Only the single voltage reaches the
// receiver, including during a cut. A delay can keep ringing across a cut.
static bool patch(options *o,const char *kind,const char *a,const char *b) {
    dg_graph *g=o->channel;
    dg_node in=o->wire;
    double x,y;
    if (!strcmp(kind,"cut") || !strcmp(kind,"window") || !strcmp(kind,"unsync")) {
        size_t start,count;
        if (!sample_time(a,&start) || !sample_time(b,&count)) return false;
        if (!strcmp(kind,"cut")) {
            dg_node zero=dg_mix(g,DG_INPUT,0,DG_INPUT,0);
            o->wire=dg_switch(g,in,zero,start,count);
        } else if (!strcmp(kind,"unsync")) {
            dg_node limited=dg_clip(g,in,-.12,DBL_MAX);
            o->wire=dg_switch(g,in,limited,start,count);
        } else o->wire=dg_switch(g,DG_INPUT,in,start,count);
    } else if (!strcmp(kind,"noise")) {
        uint32_t seed;
        if (!number(a,&x) || !parse_seed(b,&seed)) return false;
        o->wire=dg_mix(g,in,1,dg_noise(g,seed,x),1);
    } else if (!strcmp(kind,"sine")) {
        if (!number(a,&x) || !number(b,&y)) return false;
        o->wire=dg_mix(g,in,1,dg_sine(g,x,y),1);
    } else if (!strcmp(kind,"feedback")) {
        if (!number(a,&x) || x<=0 || x>1e6 || !number(b,&y) || fabs(y)>=1) return false;
        dg_node delay=dg_delay(g,in,(size_t)round(x*(DG_PAL_RATE/1000000.)));
        o->wire=dg_mix(g,in,1,delay,y);
        if (!dg_delay_connect(g,delay,o->wire)) return false;
    } else return false;
    o->flywheel=true;
    return o->wire!=DG_INVALID;
}

static bool parse(options *o,int argc,char **argv) {
    bool height_set=false;
    for (int i=1;i<argc;++i) {
        const char *key=argv[i];
        if (!strcmp(key,"--physical")) { o->physical=o->pll=true; continue; }
        if (!strcmp(key,"--typed-channel")) { o->typed=true; continue; }
        if (!strcmp(key,"--loaded")) { o->loaded=true; continue; }
        if (!strcmp(key,"--vhs-detect")) { o->vhs.detect_rf=true; continue; }
        if (!strcmp(key,"--vhs-truth")) { o->vhs.truth=true; continue; }
        if (!strcmp(key,"--vhs-strict")) { o->strict_record=true; continue; }
        if (!strcmp(key,"--compensate")) { o->vhs.compensate=true; continue; }
        if (!strcmp(key,"--chroma-2h")) { o->vhs.chroma_2h=true; continue; }
        if (!strcmp(key,"--flywheel")) { o->flywheel=true; continue; }
        if (!strcmp(key,"--pll")) { o->pll=true; continue; }
        if (!strcmp(key,"--crt-video")) { o->crt_video=o->preview=true; continue; }
        if (!strcmp(key,"--display")) { o->preview=true; continue; }
        if (!strcmp(key,"--camcorder")) { o->camera.camcorder=true; continue; }
        if (!strcmp(key,"--camera-log")) { o->camera_log=true; continue; }
        if (!strcmp(key,"--sensor-only")) {
            o->camera.sensor_only=o->camera.lens=o->camera.camcorder=true;
            continue;
        }
        if (!strcmp(key,"--lens")) { o->camera.lens=true; o->camera.camcorder=true; continue; }
        if (!strcmp(key,"--linear-rgb")) { o->camera.linear=true; continue; }
        if (!strcmp(key,"--projected")) { o->camera.projected=true; continue; }
        if (!strcmp(key,"--no-title")) { o->no_title=true; continue; }
        if (++i==argc || !*argv[i]) return false;
        const char *arg=argv[i];
        if (!strcmp(key,"--out")) o->out=arg;
        else if (!strcmp(key,"--rise-ns")) {
            if (!number(arg,&o->rise_ns) || o->rise_ns<20 || o->rise_ns>500) return false;
        }
        else if (!strcmp(key,"--termination-ohm")) {
            if (!number(arg,&o->termination) || o->termination<10 || o->termination>10000) return false;
        }
        else if (!strcmp(key,"--resampler")) {
            if (strcmp(arg,"cubic") && strcmp(arg,"sinc")) return false;
            o->sinc=!strcmp(arg,"sinc");
            o->pll=true;
        }
        else if (!strcmp(key,"--raster-out")) o->raster=arg;
        else if (!strcmp(key,"--input")) o->input=arg;
        else if (!strcmp(key,"--image")) o->image=arg;
        else if (!strcmp(key,"--mix-b") || !strcmp(key,"--mix-rgb")) {
            if (o->mix_path) return false;
            o->mix_path=arg;
            o->mix_rgb=!strcmp(key,"--mix-rgb");
            o->pll=true;
        } else if (!strcmp(key,"--b-ppm")) {
            if (!number(arg,&o->b_ppm) || fabs(o->b_ppm)>2000) return false;
            o->mix_control=true;
        } else if (!strcmp(key,"--b-offset-ms")) {
            if (!number(arg,&o->b_offset_ms) || fabs(o->b_offset_ms)>SIZE_MAX/(double)DG_PAL_RATE*1000) return false;
            o->mix_control=true;
        } else if (!strcmp(key,"--mix-point")) {
            size_t at;
            double gain;
            if (!sample_time(arg,&at) || ++i==argc || !number(argv[i],&gain) || gain<0 || gain>1 ||
                (o->point_count && at<=o->points[o->point_count-1].sample)) return false;
            o->points[o->point_count++]=(dg_mix_point){at,gain};
            o->mix_control=true;
        }
        else if (!strcmp(key,"--tx-ppm") || !strcmp(key,"--rx-ppm") ||
                 !strcmp(key,"--adc-ppm") || !strcmp(key,"--fsc-ppm") ||
                 !strcmp(key,"--v-ppm") || !strcmp(key,"--colour-ppm")) {
            double *ppm=!strcmp(key,"--tx-ppm") ? &o->tx_ppm : !strcmp(key,"--rx-ppm") ? &o->rx_ppm :
                        !strcmp(key,"--adc-ppm") ? &o->adc_ppm : !strcmp(key,"--fsc-ppm") ? &o->fsc_ppm :
                        !strcmp(key,"--v-ppm") ? &o->v_ppm : &o->colour_ppm;
            if (ppm==&o->fsc_ppm) o->fsc_set=true;
            if (!number(arg,ppm) || fabs(*ppm)>(ppm==&o->v_ppm ? 20000 : 2000)) return false;
            o->pll=true;
        }
        else if (!strcmp(key,"--omit-h") || !strcmp(key,"--omit-v") || !strcmp(key,"--omit-burst")) {
            interval *window=!strcmp(key,"--omit-h") ? &o->omit_h :
                             !strcmp(key,"--omit-v") ? &o->omit_v : &o->omit_burst;
            size_t count;
            if (window->end || !sample_time(arg,&window->begin) || ++i==argc ||
                !sample_time(argv[i],&count) || !count || count>SIZE_MAX-window->begin) return false;
            window->end=window->begin+count;
            o->pll=true;
        }
        else if (!strcmp(key,"--cvbs")) {
            if (argc-i<3 || !patch(o,arg,argv[i+1],argv[i+2])) return false;
            i+=2;
        }
        else if (!strcmp(key,"--frames")) {
            if (!integer(arg,UINT32_MAX,&o->frames) || !o->frames) return false;
        } else if (!strcmp(key,"--input-size")) {
            if (!integer(arg,UINT32_MAX,&o->width) || !o->width || ++i==argc ||
                !integer(argv[i],UINT32_MAX,&o->height) || !o->height) return false;
        } else if (!strcmp(key,"--pal03")) {
            if (!strcmp(arg,"black")) o->scene=SCENE_BLACK;
            else if (!strcmp(arg,"50i")) o->scene=SCENE_50I;
            else if (!strcmp(arg,"25p")) o->scene=SCENE_25P;
            else if (!strcmp(arg,"image")) o->scene=SCENE_IMAGE;
            else if (!strcmp(arg,"video")) o->scene=SCENE_VIDEO;
            else if (!strcmp(arg,"replay")) o->scene=SCENE_REPLAY;
            else if (!strcmp(arg,"tape")) o->scene=SCENE_TAPE;
            else return false;
        } else if (!strcmp(key,"--vhs-erase") || !strcmp(key,"--vhs-write")) {
            vhs_edit *e=&o->edits[o->edit_count++];
            if (!strcmp(key,"--vhs-write")) {
                e->clip=arg;
                if (++i==argc || !sample_time(argv[i],&e->from) || ++i==argc) return false;
                arg=argv[i];
            }
            if (!sample_time(arg,&e->start) || ++i==argc || !sample_time(argv[i],&e->count) ||
                !e->count || ++i==argc || !number(argv[i],&e->peak) || e->peak<0) return false;
        } else if (!strcmp(key,"--vhs-save")) {
            if (o->vhs_save) return false;
            o->vhs_save=arg;
        } else if (!strcmp(key,"--vhs")) {
            if (!strcmp(arg,"sp")) o->vhs.profile=DG_VHS_SP;
            else if (!strcmp(arg,"worn")) o->vhs.profile=DG_VHS_WORN;
            else if (!strcmp(arg,"tracking")) o->vhs.profile=DG_VHS_TRACKING;
            else return false;
        } else if (!strcmp(key,"--tape-seed")) {
            if (!parse_seed(arg,&o->vhs.tape_seed)) return false;
            o->tape_seed_set=true;
        } else if (!strcmp(key,"--dropouts")) {
            if (!number(arg,&o->vhs.dropouts) || o->vhs.dropouts<0 || o->vhs.dropouts>10) return false;
            o->vhs.custom_dropouts=true;
        } else if (!strcmp(key,"--vhs-scar")) {
            dg_vhs_scar *s=&o->vhs.scar;
            if (s->radius_mm || !number(arg,&s->x_mm) || s->x_mm<0 ||
                ++i==argc || !number(argv[i],&s->y_mm) || s->y_mm<0 || s->y_mm>12.65 ||
                ++i==argc || !number(argv[i],&s->radius_mm) ||
                s->radius_mm<=0 || s->radius_mm>12.65) return false;
        } else if (!strcmp(key,"--tracking-um")) {
            if (!number(arg,&o->vhs.tracking_um) || fabs(o->vhs.tracking_um)>49) return false;
            o->tracking_set=true;
        } else if (!strcmp(key,"--instability")) {
            if (!number(arg,&o->vhs.instability) || o->vhs.instability<0 || o->vhs.instability>2) return false;
        } else if (!strcmp(key,"--event-rate")) {
            if (!number(arg,&o->vhs.event_rate) || o->vhs.event_rate<0 || o->vhs.event_rate>12) return false;
        } else if (!strcmp(key,"--exposure-ms")) {
            if (!number(arg,&o->exposure) || o->exposure<.001 || o->exposure>40) return false;
            o->preview=true;
        } else if (!strcmp(key,"--depth")) {
            o->camera.depth=arg;
        } else if (!strcmp(key,"--focus-track")) {
            o->camera.focus_track=arg;
        } else if (!strcmp(key,"--depth-near-m") || !strcmp(key,"--depth-far-m")) {
            double *m=!strcmp(key,"--depth-near-m") ? &o->camera.depth_near_m : &o->camera.depth_far_m;
            if (!number(arg,m) || *m<.1 || *m>10000) return false;
        } else if (!strcmp(key,"--focus-m")) {
            if (!number(arg,&o->camera.focus_m) || o->camera.focus_m<.1 || o->camera.focus_m>10000) return false;
        } else if (!strcmp(key,"--f-number")) {
            if (!number(arg,&o->camera.f_number) || o->camera.f_number<1 || o->camera.f_number>32) return false;
        } else if (!strcmp(key,"--shutter-ms")) {
            if (!number(arg,&o->camera.shutter_ms) || o->camera.shutter_ms<.001 || o->camera.shutter_ms>20) return false;
        } else if (!strcmp(key,"--gain")) {
            if (!number(arg,&o->camera.gain) || o->camera.gain<=0 || o->camera.gain>100) return false;
        } else if (!strcmp(key,"--input-fps")) {
            if (!number(arg,&o->camera.fps) || o->camera.fps<1 || o->camera.fps>1000) return false;
        } else if (!strcmp(key,"--ccd-smear")) {
            if (!number(arg,&o->camera.smear) || o->camera.smear<0 || o->camera.smear>1) return false;
        } else if (!strcmp(key,"--source-height")) {
            height_set=true;
            if (!integer(arg,576,&o->camera.source_height)) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--sensor-noise")) {
            if (!number(arg,&o->camera.sensor_noise) || o->camera.sensor_noise<0 || o->camera.sensor_noise>3) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--detail-h") || !strcmp(key,"--detail-v")) {
            double *gain=!strcmp(key,"--detail-h") ? &o->camera.detail_h : &o->camera.detail_v;
            if (!number(arg,gain) || *gain<0 || *gain>1) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--detail-radius")) {
            if (!integer(arg,12,&o->camera.detail_radius) || !o->camera.detail_radius) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--drift")) {
            if (!number(arg,&o->camera.drift) || o->camera.drift<0 || o->camera.drift>3) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--lag")) {
            if (!number(arg,&o->camera.lag) || o->camera.lag<0 || o->camera.lag>.95) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--camera-seed")) {
            if (!parse_seed(arg,&o->camera.camera_seed)) return false;
            o->camera_seed_set=true;
        } else if (!strcmp(key,"--device-seed")) {
            if (!parse_seed(arg,&o->camera.device_seed)) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--decay-ms")) {
            if (!number(arg,&o->decay) || o->decay<.001 || o->decay>1000) return false;
            o->preview=true;
        } else if (!strcmp(key,"--echo")) {
            if (!number(arg,&o->echo)) return false;
        } else if (!strcmp(key,"--noise")) {
            if (!number(arg,&o->noise) || o->noise<0) return false;
        } else if (!strcmp(key,"--channel-c-pf")) {
            if (!number(arg,&o->channel_c_pf) || o->channel_c_pf<0) return false;
        } else if (!strcmp(key,"--sync-r")) {
            if (!number(arg,&o->sync_r) || o->sync_r<=0) return false;
        } else if (!strcmp(key,"--sync-c-pf")) {
            if (!number(arg,&o->sync_c_pf) || o->sync_c_pf<=0) return false;
        } else if (!strcmp(key,"--block")) {
            if (!integer(arg,1048576,&o->block) || !o->block) return false;
        } else if (!strcmp(key,"--seed")) {
            if (!parse_seed(arg,&o->seed)) return false;
        } else if (!strcmp(key,"--drop-burst")) {
            if (!integer(arg,DG_PAL_ROWS/2-1,&o->drop_first) || ++i==argc ||
                !integer(argv[i],DG_PAL_ROWS/2-o->drop_first,&o->drop_count) ||
                !o->drop_count) return false;
        } else return false;
    }
    camera_settings *cam=&o->camera;
    if (o->camera_log && (!cam->lens || o->scene!=SCENE_VIDEO || o->raster)) return false;
    if (cam->sensor_only && (cam->projected || cam->depth || cam->focus_m || cam->f_number ||
                             o->scene!=SCENE_VIDEO)) return false;
    if (cam->depth) {
        if (o->scene!=SCENE_VIDEO || !cam->lens || cam->projected ||
            (cam->focus_track && cam->focus_m) || (height_set && cam->source_height)) return false;
        cam->source_height=0;
        if (!cam->depth_near_m) cam->depth_near_m=.1;
        if (!cam->depth_far_m) cam->depth_far_m=12;
        if (cam->depth_near_m>=cam->depth_far_m) return false;
    } else if (cam->focus_track || cam->depth_near_m || cam->depth_far_m) return false;
    if (o->raster && (!o->scene || o->preview)) return false;
    if (cam->projected && (!cam->linear || cam->focus_m)) return false;
    if ((cam->linear || cam->fps || o->frames) && o->scene!=SCENE_VIDEO) return false;
    bool direct50=!cam->camcorder && cam->fps==50;
    if (!cam->lens && (cam->linear || (cam->fps && !direct50) || cam->gain || cam->focus_m ||
                       cam->f_number || cam->shutter_ms ||
                       o->camera_seed_set || o->sensor_controls)) return false;
    if (!o->camera_seed_set) cam->camera_seed=o->seed;
    if (!cam->fps) cam->fps=25;
    if (!cam->focus_m) cam->focus_m=3;
    if (!cam->f_number) cam->f_number=2;
    if (!cam->shutter_ms) cam->shutter_ms=20;
    if (o->camera.camcorder && o->scene!=SCENE_VIDEO && o->scene!=SCENE_IMAGE) return false;
    if (o->width && o->scene!=SCENE_VIDEO) return false;
    if (!o->width) { o->width=768; o->height=DG_PAL_ROWS; }
    if (o->camera.smear && o->scene!=SCENE_IMAGE && !o->camera.camcorder) return false;
    if (o->edit_count && o->scene!=SCENE_TAPE) return false;
    if (o->scene==SCENE_TAPE && ((o->vhs_save && !o->edit_count) || o->tape_seed_set ||
                                 o->vhs.custom_dropouts || o->vhs.scar.radius_mm)) return false;
    if ((o->vhs_save || o->scene==SCENE_TAPE) && !o->vhs.profile) o->vhs.profile=DG_VHS_SP;
    if (o->fsc_set && (o->scene==SCENE_REPLAY || o->vhs.profile)) {
        fputs("--fsc-ppm requires a generated PAL source without VHS.\n",stderr);
        return false;
    }
    if (o->sinc && o->mix_path) {
        fputs("--resampler sinc currently requires a single source.\n",stderr);
        return false;
    }
    if ((o->termination || o->rise_ns) && !o->physical) return false;
    if (o->physical && (o->raster || o->mix_path)) {
        fputs("--physical needs one PAL-03 source and a diagnostics directory.\n",stderr);
        return false;
    }
    if (!o->termination) o->termination=75;
    if (!o->rise_ns) o->rise_ns=200;
    if (o->mix_control && !o->mix_path) return false;
    if (o->pll) o->flywheel=true;
    if ((o->preview || o->vhs.profile || o->flywheel) && !o->scene) return false;
    if (!o->vhs.profile && (o->vhs.instability>=0 || o->vhs.event_rate>=0)) return false;
    if (o->vhs.instability<0) o->vhs.instability=o->vhs.event_rate>=0 ? 1 : 0;
    if (o->vhs.event_rate<0) o->vhs.event_rate=o->vhs.instability ? 2.4 : 0;
    if (!o->vhs.instability && o->vhs.event_rate) return false;
    if (o->vhs.instability) o->flywheel=true;
    if (o->vhs.truth && o->vhs.compensate) return false;
    if (o->vhs.detect_rf && o->raster) return false;
    if ((o->strict_record || o->vhs.detect_rf || o->vhs.truth || o->vhs.compensate || o->vhs.chroma_2h || o->tape_seed_set || o->vhs.custom_dropouts ||
         o->tracking_set || o->vhs.scar.radius_mm) && !o->vhs.profile) return false;
    o->vhs.player_seed=o->seed;
    if (o->no_title && o->scene!=SCENE_50I && o->scene!=SCENE_25P) return false;
    if (o->scene && o->drop_count) {
        if (o->scene!=SCENE_VIDEO || o->vhs.profile || o->omit_burst.end) return false;
        o->pll=o->flywheel=true;
    }
    if (o->scene) return (o->image!=NULL)==(o->scene==SCENE_IMAGE)
                         && (o->input!=NULL)==(o->scene==SCENE_REPLAY || o->scene==SCENE_VIDEO ||
                                               o->scene==SCENE_TAPE);
    return o->drop_first+o->drop_count<=DEMO_LINES && !(o->input && (o->image || o->drop_count));
}

typedef struct {
    dg_pal_line *lines;
    size_t count,capacity,colors;
    scope capture;
    bool fields,flywheel,pll;
    double *playback;
    dg_vhs_trace *trace;
    size_t traces,trace_capacity;
    pal_pulse *pulses;
    size_t pulse_count,pulse_capacity;
} result;

static bool pulse_trace(void *context,const pal_pulse *pulse) {
    result *res=context;
    if (res->pulse_count==res->pulse_capacity) return false;
    res->pulses[res->pulse_count++]=*pulse;
    return true;
}

static bool write_pulses(const char *path,const result *res) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool ok=fputs("fall_sample,rise_sample,width_samples,quality,black_V,gain\n",f)>=0;
    for (size_t i=0;ok && i<res->pulse_count;++i) {
        const pal_pulse *p=res->pulses+i;
        ok=fprintf(f,"%.9f,%.9f,%.9f,%.8f,%.9g,%.9g\n",p->fall,p->rise,p->rise-p->fall,
                   p->quality,p->black,p->gain)>=0;
    }
    return fclose(f)==0 && ok;
}

static bool edit_tape(dg_vhs_tape *t,const vhs_edit *e) {
    if (!e->clip) return dg_vhs_erase(t,e->start,e->count,e->peak);
    dg_vhs_tape *clip=dg_vhs_load(e->clip);
    if (!clip) {
        fprintf(stderr,"Cannot load VHS clip: %s\n",e->clip);
        return false;
    }
    bool ok=dg_vhs_overwrite(t,e->start,clip,e->from,e->count,e->peak);
    dg_vhs_destroy(clip);
    return ok;
}

static bool trace_line(void *context,const dg_vhs_trace *t) {
    result *res=context;
    if (res->traces==res->trace_capacity) return false;
    res->trace[res->traces++]=*t;
    return true;
}

static bool play(const options *o,const dg_vhs_tape *tape,size_t length,result *res) {
    res->playback=malloc(length*sizeof(double));
    res->trace_capacity=length/DG_PAL_H+1;
    res->trace=malloc(res->trace_capacity*sizeof(*res->trace));
    return res->playback && res->trace &&
        dg_vhs_replay(tape,res->playback,length,&o->vhs,trace_line,res);
}

static bool write_trace(const char *path,const result *res,const dg_vhs_options *vhs) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool comb=vhs->chroma_2h,truth=vhs->truth;
    bool ok=fputs("sample,offset_samples,contact,switching,drop_first,drop_length,replaced",f)>=0;
    if (res->flywheel) ok=ok && fputs(",crease,slip,fade,sync_gain,burst_gain,burst_error_rad",f)>=0;
    ok=ok && fputs(",track,head_x_mm,head_y_mm,cross_um,overlap,scar_first,scar_length",f)>=0;
    ok=ok && fputs(",side_delta,side_overlap,main_rf,side_rf,mixed_rf,side_chroma",f)>=0;
    if (truth) ok=ok && fputs(",slope,delay_c,y0,y0_end,y1,y1_end,c0,c0_end,c1,c1_end",f)>=0;
    if (vhs->detect_rf) ok=ok && fputs(",rf_min,rf_rms,rf_first,rf_events,rf_drop_samples,rf_loss_samples",f)>=0;
    if (comb) ok=ok && fputs(",chroma_in,chroma_out,comb_samples",f)>=0;
    ok=ok && fputc('\n',f)!=EOF;
    for (size_t i=0;ok && i<res->traces;++i) {
        const dg_vhs_trace *t=res->trace+i;
        ok=fprintf(f,"%" PRIu64 ",%.*f,%.6f,%d,%u,%u,%u",t->start,truth ? 17 : 6,t->offset,t->contact,
                   t->switching,t->first,t->length,t->replaced)>=0;
        if (res->flywheel) ok=ok && fprintf(f,",%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",t->crease,
            t->slip,t->fade,t->sync_gain,t->burst_gain,t->burst_error)>=0;
        ok=ok && fprintf(f,",%" PRIu32 ",%.9f,%.9f,%.6f,%.6f,%u,%u",t->track,
            t->x_mm,t->y_mm,t->cross_um,t->overlap,t->scar_first,t->scar_length)>=0;
        ok=ok && fprintf(f,",%d,%.9f,%.9f,%.9f,%.9f,%.9f",t->side_delta,t->side_overlap,
            t->main_rf,t->side_rf,t->mixed_rf,t->side_chroma)>=0;
        if (truth) {
            ok=ok && fprintf(f,",%.17g,%.17g",t->slope,t->colour_delay)>=0;
            for (int channel=0;channel<2;channel++) {
                const dg_vhs_range *r=channel ? t->replaced_c : t->replaced_y;
                for (int k=0;k<2;k++) ok=ok && fprintf(f,",%u,%u",r[k].first,r[k].end)>=0;
            }
        }
        if (vhs->detect_rf) ok=ok && fprintf(f,",%.9f,%.9f,%u,%u,%u,%u",t->rf_min,t->rf_rms,
            t->rf_first,t->rf_events,t->rf_drop_samples,t->rf_loss_samples)>=0;
        if (comb) ok=ok && fprintf(f,",%.9f,%.9f,%u",t->chroma_in,t->chroma_out,t->comb_samples)>=0;
        ok=ok && fputc('\n',f)!=EOF;
    }
    return fclose(f)==0 && ok;
}

static bool collect(void *context,const dg_pal_line *line) {
    result *res=context;
    if (res->fields && (!line->field || dg_pal625_row(line->number-1)<0)) return true;
    if (res->count>=INT32_MAX) return false;
    if (res->count==res->capacity) {
        if (res->capacity>SIZE_MAX/sizeof(*line)/2) return false;
        size_t cap=res->capacity ? 2*res->capacity : DEMO_LINES;
        dg_pal_line *lines=realloc(res->lines,cap*sizeof(*line));
        if (!lines) return false;
        res->lines=lines;
        res->capacity=cap;
    }
    res->lines[res->count++]=*line;
    res->colors+=line->state==DG_PAL_COLOR;
    return true;
}

// Test generator on an aligned PAL-03 source. Blank only the indicated
// transmitter slots. No fault information is passed to the receiver.
static bool omit_reference(const options *o,size_t time,uint64_t source) {
    unsigned h=source%DG_PAL_H,v=source%DG_PAL_FIELD;
    bool broad=v<5*DG_PAL_H/2 && v%(DG_PAL_H/2)<655;
    bool regular=v>=5*DG_PAL_H && v<DG_PAL_FIELD-5*DG_PAL_H/2;
    int row=dg_pal625_row(source/DG_PAL_H);
    bool drop=row>=0 && (unsigned)row/2>=o->drop_first &&
              (unsigned)row/2<o->drop_first+o->drop_count;
    return (broad && time>=o->omit_v.begin && time<o->omit_v.end) ||
           (regular && h<113 && time>=o->omit_h.begin && time<o->omit_h.end) ||
           (regular && h>=134 && h<188 && (drop ||
            (time>=o->omit_burst.begin && time<o->omit_burst.end)));
}

static bool render(const options *o,const double *source,size_t length,result *res) {
    dg_clock tx_clock,b_clock;
    if (!dg_clock_init(&tx_clock,1,1,o->tx_ppm,o->adc_ppm) ||
        !dg_clock_init(&b_clock,1,1,o->b_ppm,o->adc_ppm)) return false;
    bool resample=tx_clock.denominator!=1 || tx_clock.step.tick!=1;
    dg_waveform b={NULL,0,dg_clock_rate(&b_clock),o->b_offset_ms*(DG_PAL_RATE/1000)};
    double *second=NULL;
    const double rs=o->loaded ? 75*o->termination/(75+o->termination) : 0, r=o->sync_r, c=o->sync_c_pf*1e-12;
    double delay=ceil(DG_PAL_RATE*(r+rs)*c*log(2.0));
    if (!(delay>=1 && delay<=DG_PAL_MAX_LAG+1)) {
        fprintf(stderr,"Sync filter delay outside the receiver range (0..%d samples).\n",DG_PAL_MAX_LAG);
        return false;
    }
    unsigned lag=(unsigned)delay-1;
    dg_graph *g=o->channel;
    dg_pal_receiver *rx=dg_pal_receiver_create(lag);
    double *block=malloc((o->typed ? 5 : 4)*o->block*sizeof(*block));
    pal_channel compiled={0};
    dg_runtime *runtime=NULL;
    bool ok=false;
    pal_input *front=NULL;
    pal_driver driver;
    dg_bridge *bridge=NULL;
    size_t consumed=0;
    if (!rx || !block) goto done;
    if (o->physical) {
        if (!pal_driver_init(&driver,o->rise_ns,o->termination)) goto done;
        front=malloc(sizeof(*front));
        // Accepted pulses occupy at least 50 samples, even at the width tolerance.
        res->pulse_capacity=length/48+1;
        if (res->pulse_capacity>SIZE_MAX/sizeof(pal_pulse)) goto done;
        res->pulses=malloc(res->pulse_capacity*sizeof(pal_pulse));
        if (!front || !res->pulses) goto done;
        pal_input_init(front,pulse_trace,res);
    }
    if (o->sinc && resample) {
        uint64_t den=tx_clock.denominator;
        uint64_t step=tx_clock.step.tick*den+tx_clock.step.remainder;
        bridge=dg_bridge_create(step,den,0,step,0);
        if (!bridge) goto done;
    }
    if (o->mix_path) {
        camera_settings direct={.fps=25};
        second=o->mix_rgb ? video625(o->mix_path,768,576,&direct,0,&b.count,NULL) :
                            read_signal(o->mix_path,&b.count);
        if (!second) { fputs("Cannot load mixer input B.\n",stderr); goto done; }
        b.samples=second;
    }
    if (o->pll) {
        double threshold=DG_PAL_RATE*(r+rs)*c*log(2.);
        if (!dg_pal_receiver_pll(rx,o->rx_ppm,front ? threshold : fmax(0,threshold-.5)) ||
            !dg_pal_receiver_oscillators(rx,o->v_ppm,o->colour_ppm)) goto done;
    } else if (o->flywheel) dg_pal_receiver_flywheel(rx,true);

    dg_probe taps[]={{0,block},{0,block+o->block},{0,block+2*o->block}};
    if (o->typed) {
        compiled=pal_channel_compile(o->seed,o->echo,o->noise,o->channel_c_pf*1e-12,r,rs,c);
        runtime=dg_runtime_create(compiled.plan);
        if (!runtime) goto done;
    } else {
        dg_node echo=dg_delay(g,o->wire,DG_PAL_RATE/1000000);
        dg_node sum=dg_mix(g,o->wire,1,echo,o->echo);
        dg_node noise=dg_noise(g,o->seed,o->noise);
        dg_node channel=dg_mix(g,sum,1,noise,1);
        if (o->channel_c_pf>0)
            channel=dg_lowpass_rc(g,channel,100,o->channel_c_pf*1e-12);
        dg_node sync=dg_lowpass_rc(g,channel,r+rs,c);
        dg_node video=channel;
        if (o->loaded) {
            dg_node initial=dg_delay(g,sync,1);
            video=dg_mix(g,channel,r/(r+rs),initial,rs/(r+rs));
        }
        taps[0].node=channel;
        taps[1].node=video;
        taps[2].node=sync;
    }
    while (dg_graph_position(g)<length) {
        size_t start=(size_t)dg_graph_position(g);
        size_t n=length-start<o->block ? length-start : o->block;
        const double *input=source+start;
        bool omit=(o->scene && o->drop_count) || o->omit_h.end || o->omit_v.end || o->omit_burst.end;
        if (resample || omit || second) {
            double *tx=block+3*o->block;
            if (bridge) {
                dg_transfer r;
                if (!dg_bridge_process(bridge,source+consumed,length-consumed,true,tx,n,&r)) goto done;
                consumed+=r.consumed;
                if (r.produced<n && !r.finished) goto done;
                // The offline capture window is fixed in ADC ticks.
                for (size_t i=r.produced;i<n;++i) tx[i]=0;
            }
            for (size_t i=0;(!bridge || omit) && i<n;++i) {
                uint64_t tick=resample ? tx_clock.now.tick : start+i;
                if (!bridge) tx[i]=resample ? dg_voltage_fraction(source,length,tick,dg_clock_phase(&tx_clock)) : input[i];
                if (omit && omit_reference(o,start+i,tick)) tx[i]=0;
                if (resample && !dg_clock_advance(&tx_clock,1)) goto done;
            }
            if (second) dg_mix_block(tx,n,start,&b,o->points,o->point_count);
            input=tx;
        }
        if (front) {
            double *wire=block+3*o->block;
            for (size_t i=0;i<n;++i) wire[i]=pal_drive(&driver,input[i]);
            input=wire;
        }
        if (runtime) {
            dg_probe wire={o->wire,block+4*o->block};
            dg_feed feed={compiled.input,wire.samples};
            dg_tap out[]={{compiled.channel,taps[0].samples},{compiled.video,taps[1].samples},
                          {compiled.sync,taps[2].samples}};
            if (!dg_render(g,input,n,&wire,1) || !dg_patch_process(runtime,n,&feed,1,out,3)) goto done;
        } else if (!dg_render(g,input,n,taps,3)) goto done;
        if (start<DG_PAL_H) {
            size_t bytes=(n<DG_PAL_H-start ? n : DG_PAL_H-start)*sizeof(double);
            memcpy(res->capture.channel+start,taps[0].samples,bytes);
            memcpy(res->capture.video+start,taps[1].samples,bytes);
            memcpy(res->capture.sync+start,taps[2].samples,bytes);
        }
        if (front) {
            if (!pal625_receive(rx,front,taps[1].samples,taps[2].samples,n,collect,res)) goto done;
        } else if (!dg_pal_decode(rx,taps[1].samples,taps[2].samples,n,collect,res)) goto done;
    }
    ok=true;
done:
    free(front);
    dg_runtime_destroy(runtime);
    dg_plan_destroy(compiled.plan);
    dg_bridge_destroy(bridge);
    free(second);
    free(block);
    dg_pal_receiver_destroy(rx);
    return ok;
}

static bool write_lines(const char *path,const result *res,const options *o) {
    static const char *const names[]={"no_burst","acquiring","color"};
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool ok=fputs("sample,burst_V,burst_rad,pal_sign,state",f)>=0;
    if (res->fields) ok=ok && fputs(",field,origin,phase_rad,line,row",f)>=0;
    if (res->flywheel) ok=ok && fputs(",h_sync,v_sync,h_error,v_error,expansion,saturation",f)>=0;
    if (res->pll) ok=ok && fputs(",h_locked,h_phase,h_period,v_locked,v_phase,v_period,c_sync,c_locked,c_phase,c_hz,h_predict,h_edge,v_predict,v_edge,parity_sync,field_id,c_predict,c_reference",f)>=0;
    if (o->mix_path) ok=ok && fputs(",mix_b,a_edge,b_edge",f)>=0;
    ok=ok && fputc('\n',f)!=EOF;
    for (size_t i=0;ok && i<res->count;++i) {
        const dg_pal_line *l=&res->lines[i];
        ok=fprintf(f,"%" PRIu64 ",%.10g,%.12g,%d,%s",l->start,l->burst_v,l->burst_rad,
                   l->sign,names[l->state])>=0;
        if (res->fields) ok=ok && fprintf(f,",%u,%" PRIu64 ",%.12g,%u,%d",l->field,
            l->origin,l->phase_rad,l->number,dg_pal625_row(l->number-1))>=0;
        if (res->flywheel) ok=ok && fprintf(f,",%d,%d,%.6f,%.6f,%.6f,%.6f",l->h_sync,
            l->v_sync,l->h_error,l->v_error,l->expansion,l->saturation)>=0;
        if (res->pll) ok=ok && fprintf(f,",%d,%.6f,%.9f",l->h_locked,l->h_phase,l->h_period)>=0;
        if (res->pll) ok=ok && fprintf(f,",%d,%.6f,%.6f,%d,%d,%.8f,%.5f",l->v_locked,
            l->v_phase,l->v_period,l->c_sync,l->c_locked,l->c_phase,l->c_hz)>=0;
        if (res->pll) {
            ok=ok && fprintf(f,",%.9f,",l->h_predict)>=0;
            if (l->h_sync) ok=ok && fprintf(f,"%.9f",l->h_edge)>=0;
            ok=ok && fprintf(f,",%.9f,",l->v_predict)>=0;
            if (l->v_sync) ok=ok && fprintf(f,"%.9f",l->v_edge)>=0;
            ok=ok && fprintf(f,",%d,%d,%.12f,",l->parity_sync,l->field_id,l->c_predict)>=0;
            if (l->c_sync) ok=ok && fprintf(f,"%.12f",l->c_reference)>=0;
        }
        if (o->mix_path) {
            // Offline comparison only. Neither phase is available to the PLL.
            double adc=1+o->adc_ppm*1e-6;
            double ra=(1+o->tx_ppm*1e-6)/adc,rb=(1+o->b_ppm*1e-6)/adc;
            double pa=remainder(l->start*ra,DG_PAL_H)/ra;
            double pb=remainder(l->start*rb+o->b_offset_ms*(DG_PAL_RATE/1000),DG_PAL_H)/rb;
            ok=ok && fprintf(f,",%.9f,%.6f,%.6f",dg_mix_balance(o->points,o->point_count,l->start),pa,pb)>=0;
        }
        ok=ok && fputc('\n',f)!=EOF;
    }
    return fclose(f)==0 && ok;
}

// Weave only adjacent fields from the same frame. Missing rows stay black.
static dg_pal_line *last_frame(const result *res) {
    dg_pal_line *frame=calloc(DG_PAL_ROWS,sizeof(*frame));
    if (!frame) return NULL;
    const dg_pal_line *end=res->lines+res->count-1;
    for (size_t i=res->count;i>0;--i) {
        const dg_pal_line *l=res->lines+i-1;
        if (l->origin!=end->origin && !(end->field%2==0 && l->field+1==end->field &&
                                          (res->pll ? end->origin-l->origin<2*DG_PAL_FIELD :
                                                      end->origin-l->origin==DG_PAL_FIELD))) break;
        frame[dg_pal625_row(l->number-1)]=*l;
    }
    return frame;
}

// MinGW stat reports the same st_ino for unrelated files on one drive.
#ifdef _WIN32
typedef BY_HANDLE_FILE_INFORMATION file_id;
static bool identify(const char *path,file_id *id) {
    HANDLE f=CreateFileA(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) {
        DWORD error=GetLastError();
        errno=error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND ? ENOENT : EACCES;
        return false;
    }
    bool ok=GetFileInformationByHandle(f,id);
    CloseHandle(f);
    if (!ok) errno=EIO;
    return ok;
}
static bool same_file(file_id a,file_id b) {
    return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber &&
           a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow;
}
#else
typedef struct stat file_id;
static bool identify(const char *path,file_id *id) { return stat(path,id)==0; }
static bool same_file(file_id a,file_id b) {
    return a.st_dev==b.st_dev && a.st_ino==b.st_ino;
}
#endif

static bool save(const options *o,const double *source,size_t length,const result *res) {
#ifdef _WIN32
    int created=_mkdir(o->out);
#else
    int created=mkdir(o->out,0777);
#endif
    if (created!=0 && errno!=EEXIST) { perror(o->out); return false; }
    enum { IMAGE, LINES, SAMPLES, PLOT, SIGNAL, FIELDS, PLAYBACK, TRACE, CAMERA, EDGES, FILE_COUNT };
    const char *files[FILE_COUNT]={"decoded.png","lines.csv","scope.csv","scope.svg","cvbs.f32","fields.png",
                                   "playback.f32","vhs.csv","camera.csv","edges.csv"};
    char paths[FILE_COUNT+DISPLAY_COUNT][4096];
    file_id input;
    const char *original=o->input ? o->input : o->image;
    bool generated=!o->input || o->scene==SCENE_VIDEO;
    if (original && !identify(original,&input)) { perror(original); return false; }
    int total=FILE_COUNT+(o->preview ? DISPLAY_COUNT : 0);
    for (int i=0;i<total;++i) {
        if (i==EDGES && !o->physical) continue;
        if (i==CAMERA && !o->camera_log) continue;
        if (i==FILE_COUNT+CRT_VIDEO && !o->crt_video) continue;
        if ((i==TRACE || i==PLAYBACK) && !res->playback) continue;
        if ((i==SIGNAL && !generated) || (i==FIELDS && !res->fields)) continue;
        const char *name=i<FILE_COUNT ? files[i] : display_names[i-FILE_COUNT];
        int n=snprintf(paths[i],sizeof paths[i],"%s/%s",o->out,name);
        if (n<0 || (size_t)n>=sizeof paths[i]) return false;
        file_id dst;
        if (!original && !o->mix_path) continue;
        if (!identify(paths[i],&dst)) {
            if (errno==ENOENT) continue;
            perror(paths[i]);
            return false;
        }
        if (original && same_file(input,dst)) {
            fprintf(stderr,"Output would overwrite input: %s\n",original);
            return false;
        }
        const char *sidecars[]={o->camera.depth,o->camera.focus_track,o->mix_path};
        for (size_t j=0;j<3;j++) {
            file_id side;
            if (sidecars[j] && (!identify(sidecars[j],&side) || same_file(side,dst))) {
                fprintf(stderr,"Cannot overwrite auxiliary input: %s\n",sidecars[j]);
                return false;
            }
        }
        for (size_t j=0;j<o->edit_count;++j) {
            const char *clip=o->edits[j].clip;
            file_id st;
            if (clip && !identify(clip,&st)) { perror(clip); return false; }
            if (clip && same_file(st,dst)) {
                fprintf(stderr,"Output would overwrite VHS clip: %s\n",clip);
                return false;
            }
        }
    }
    size_t count=length<DG_PAL_H ? length : DG_PAL_H;
    if (res->fields) {
        dg_pal_line *frame=last_frame(res);
        bool ok=frame && write_png(paths[IMAGE],frame,DG_PAL_ROWS) &&
                        write_png(paths[FIELDS],res->lines,res->count);
        if (ok && o->preview)
            ok=display(paths+FILE_COUNT,frame,res->lines,res->count,length,o->exposure,o->decay,o->crt_video);
        free(frame);
        if (!ok) return false;
    } else if (!write_png(paths[IMAGE],res->lines,res->count)) return false;
    const double *video=res->playback ? res->playback : source;
    if (res->playback && (!write_signal(paths[PLAYBACK],video,length) ||
                          !write_trace(paths[TRACE],res,&o->vhs))) return false;
    return (!o->physical || write_pulses(paths[EDGES],res))
        && (!o->camera_log || write_camera_log(paths[CAMERA],&o->camera))
        && write_lines(paths[LINES],res,o)
        && write_scope_csv(paths[SAMPLES],video,count,&res->capture)
        && write_scope_svg(paths[PLOT],video,count,&res->capture)
        && (!generated || write_signal(paths[SIGNAL],source,length));
}

int main(int argc,char **argv) {
    options opts={.out="degraded-out",.b_ppm=90,.vhs={.tape_seed=1,.instability=-1,.event_rate=-1},
                  .camera={.device_seed=1,.source_height=DEMO_LINES},
                  .decay=1,.exposure=40,.block=257,.seed=1,.sync_r=620,.sync_c_pf=510};
    if (argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    opts.edits=calloc((size_t)argc,sizeof(*opts.edits));
    opts.points=calloc((size_t)argc+3,sizeof(*opts.points));
    opts.channel=dg_graph_create(DG_PAL_RATE);
    opts.wire=DG_INPUT;
    int status=1;
    if (!opts.edits || !opts.points || !opts.channel) goto cleanup;
    if (!parse(&opts,argc,argv)) { usage(stderr); status=2; goto cleanup; }
    camera_log log={0};
    if (opts.camera_log) opts.camera.log=&log;
    struct stat file;
    if (opts.vhs_save && stat(opts.vhs_save,&file)==0) {
        fprintf(stderr,"VHS image already exists: %s\n",opts.vhs_save);
        goto cleanup;
    }
    size_t length=(opts.scene ? DG_PAL_CYCLE : DEMO_LINES)*DG_PAL_H;
    dg_clock oscillator;
    const dg_clock *carrier=NULL;
    if (opts.fsc_set && opts.fsc_ppm!=opts.tx_ppm) {
        if (!dg_clock_init(&oscillator,709379,DG_PAL_CYCLE,opts.fsc_ppm,opts.tx_ppm)) goto cleanup;
        carrier=&oscillator;
    }
    double *source=opts.scene==SCENE_TAPE ? NULL :
                    opts.scene==SCENE_VIDEO ? video625(opts.input,opts.width,opts.height,&opts.camera,opts.frames,&length,carrier) :
                    opts.input ? read_signal(opts.input,&length) :
                    opts.scene ? generate625(opts.scene,!opts.no_title,opts.image,&opts.camera,carrier) :
                    generate(opts.image,opts.drop_first,opts.drop_count);
    result res={.fields=opts.scene!=SCENE_LINES,.flywheel=opts.flywheel,.pll=opts.pll};
    dg_vhs_tape *tape=NULL;
    if (opts.scene==SCENE_TAPE) {
        tape=dg_vhs_load(opts.input);
        length=dg_vhs_count(tape);
        if (!tape) {
            fputs("Cannot load VHS tape image.\n",stderr);
            goto done;
        }
        for (size_t i=0;i<opts.edit_count;++i) {
            if (!edit_tape(tape,opts.edits+i)) {
                fprintf(stderr,"VHS edit %zu failed. Check tape bounds and 40 ms alignment.\n",i+1);
                goto done;
            }
        }
    } else if (!source) {
        fputs("Cannot load or generate the source.\n",stderr);
        goto done;
    } else if (opts.vhs.profile) {
        tape=dg_vhs_record(source,length,&opts.vhs);
        if (!tape) {
            fprintf(stderr,"VHS needs an identifiable PAL-03 recording. "
                    "No tape created (%zu input samples).\n",length);
            goto done;
        }
        if (opts.scene==SCENE_REPLAY) {
            free(source);
            source=NULL;
        }
    }
    if (tape) {
        dg_vhs_coverage c=dg_vhs_inspect(tape);
        fprintf(stderr,"VHS coverage: picture=%zu blanking=%zu bypass=%zu unknown=%zu total=%zu\n",
                c.picture,c.blanking,c.bypass,c.unknown,length);
        if (c.bypass || c.unknown) {
            if (opts.strict_record) {
                fputs("Incomplete VHS recording rejected in strict mode.\n",stderr);
                goto done;
            }
            fputs("Incomplete VHS recording: copying uncovered samples for compatibility.\n",stderr);
        }
    }
    if (tape && !play(&opts,tape,length,&res)) {
        fputs("VHS playback failed.\n",stderr);
        goto done;
    }
    if (!opts.vhs_save) {
        dg_vhs_destroy(tape);
        tape=NULL;
    }
    if (opts.mix_path && !opts.point_count) {
        opts.points[0]=(dg_mix_point){0,0};
        opts.points[1]=(dg_mix_point){length/2,1};
        opts.points[2]=(dg_mix_point){length,0};
        opts.point_count=3;
    }
    if (!render(&opts,res.playback ? res.playback : source,length,&res))
        fputs("Render failed.\n",stderr);
    else if (!res.count) fputs(opts.scene ? "No identified PAL fields.\n" : "No complete PAL-01 lines found.\n",stderr);
    else if (!(opts.raster ? (length%DG_PAL_FIELD==0 &&
               raster_write(opts.raster,res.lines,res.count,length/DG_PAL_FIELD))
               : save(&opts,source,length,&res))) fputs("Cannot save output.\n",stderr);
    else if (opts.vhs_save && !dg_vhs_save(tape,opts.vhs_save))
        fprintf(stderr,"Cannot create VHS image: %s\n",opts.vhs_save);
    else {
        printf("%zu samples, %zu lines, %zu with color. Output: %s%s\n",
               length,res.count,res.colors,opts.raster ? opts.raster : opts.out,opts.raster ? "" : "/decoded.png");
        status=0;
    }
done:
    dg_vhs_destroy(tape);
    free(log.fields);
    free(res.pulses);
    free(res.trace);
    free(res.playback);
    free(res.lines);
    free(source);
cleanup:
    free(opts.points);
    dg_graph_destroy(opts.channel);
    free(opts.edits);
    return status;
}
