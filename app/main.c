#include "degraded/signal.h"
#include "degraded/vhs.h"
#include "scope.h"
#include "display.h"
#include "source.h"
#include "samples.h"
#include "raster.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    const char *clip;
    size_t from,start,count;
    double peak;
} vhs_edit;

typedef struct {
    const char *out, *input, *image, *vhs_save, *raster;
    unsigned block, drop_first, drop_count, width, height, frames;
    uint32_t seed;
    double echo,noise,channel_c_pf,sync_r,sync_c_pf;
    bool loaded,no_title,preview,crt_video,flywheel;
    camera_settings camera;
    double exposure,decay;
    scene625 scene;
    dg_vhs_options vhs;
    vhs_edit *edits;
    size_t edit_count;
    bool tape_seed_set,camera_seed_set,sensor_controls,tracking_set;
} options;

static void usage(FILE *f) {
    fputs("degraded [--image input.png | --input cvbs.f32] [--out DIR]\n"
          "         [--loaded] [--echo GAIN] [--noise PEAK_V] [--seed N]\n"
          "         [--channel-c-pf PF] [--sync-r OHMS] [--sync-c-pf PF]\n"
          "         [--block N] [--drop-burst FIRST COUNT]\n"
          "         [--pal03 black|50i|25p|image|video|replay|tape] [--no-title]\n"
          "         [--display] [--crt-video] [--exposure-ms MS] [--decay-ms MS]\n"
          "         [--vhs sp|worn|tracking] [--tape-seed N] [--dropouts N] [--compensate]\n"
          "         [--vhs-save NEW.dgv] [--vhs-scar X_MM Y_MM RADIUS_MM] [--tracking-um -49..49]\n"
          "         [--chroma-2h] (VHS playback colour comb filter)\n"
          "         [--vhs-erase START_MS LENGTH_MS PEAK]\n"
          "         [--vhs-write CLIP.dgv FROM_MS START_MS LENGTH_MS PEAK]\n"
          "         [--instability 0..2] [--event-rate 0..12] [--flywheel]\n"
          "         [--camcorder] [--ccd-smear GAIN] (image or camcorder, 0..1)\n"
          "         [--raster-out FILE] (internal PAL field stream instead of diagnostic files)\n"
          "         [--frames N] (limit video to N complete PAL frames)\n"
          "         [--input-size WIDTH HEIGHT] (video)\n"
          "         [--lens [--focus-m M] [--f-number N] [--shutter-ms MS] [--gain G]]\n"
          "         [--source-height N] [--sensor-noise N] [--drift N] [--lag FRACTION]\n"
          "         [--camera-seed N] [--device-seed N]\n"
          "         [--input-fps FPS] [--linear-rgb [--projected]] (video with --lens)\n"
          "Lens: image or video, includes camera. Defaults: focus 3 m, f/2, 20 ms, auto gain.\n"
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
          "     --instability enables transport faults and TV hold. Event rate is per second.\n"
          "     --flywheel keeps the receiver running through damaged sync on replay.\n"
          "PAL-03: 8 generated fields, image with --image, replay with --input.\n"
          "Video: RGB24 25p, default input 768x576. Direct image/video samples 1248x256.\n"
          "Camera: use --input-size for native RGB24 or --pal03 image --image file.png.\n"
          "         Centre crop to 4:3 and integrate in linear light on the sensor.\n"
          "Default: PAL-01 test pattern, 24 MHz, output in degraded-out/.\n"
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

static bool tape_time(const char *arg,size_t *sample) {
    double ms;
    if (!number(arg,&ms) || ms<0) return false;
    double n=round(ms*(DG_PAL_RATE/1000));
    if (n>=SIZE_MAX/sizeof(double)) return false;
    *sample=(size_t)n;
    return true;
}

static bool parse(options *o,int argc,char **argv) {
    for (int i=1;i<argc;++i) {
        const char *key=argv[i];
        if (!strcmp(key,"--loaded")) { o->loaded=true; continue; }
        if (!strcmp(key,"--compensate")) { o->vhs.compensate=true; continue; }
        if (!strcmp(key,"--chroma-2h")) { o->vhs.chroma_2h=true; continue; }
        if (!strcmp(key,"--flywheel")) { o->flywheel=true; continue; }
        if (!strcmp(key,"--crt-video")) { o->crt_video=o->preview=true; continue; }
        if (!strcmp(key,"--display")) { o->preview=true; continue; }
        if (!strcmp(key,"--camcorder")) { o->camera.camcorder=true; continue; }
        if (!strcmp(key,"--lens")) { o->camera.lens=true; o->camera.camcorder=true; continue; }
        if (!strcmp(key,"--linear-rgb")) { o->camera.linear=true; continue; }
        if (!strcmp(key,"--projected")) { o->camera.projected=true; continue; }
        if (!strcmp(key,"--no-title")) { o->no_title=true; continue; }
        if (++i==argc || !*argv[i]) return false;
        const char *arg=argv[i];
        if (!strcmp(key,"--out")) o->out=arg;
        else if (!strcmp(key,"--raster-out")) o->raster=arg;
        else if (!strcmp(key,"--input")) o->input=arg;
        else if (!strcmp(key,"--image")) o->image=arg;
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
                if (++i==argc || !tape_time(argv[i],&e->from) || ++i==argc) return false;
                arg=argv[i];
            }
            if (!tape_time(arg,&e->start) || ++i==argc || !tape_time(argv[i],&e->count) ||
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
            if (!integer(arg,576,&o->camera.source_height)) return false;
            o->sensor_controls=true;
        } else if (!strcmp(key,"--sensor-noise")) {
            if (!number(arg,&o->camera.sensor_noise) || o->camera.sensor_noise<0 || o->camera.sensor_noise>3) return false;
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
            if (!integer(arg,DEMO_LINES-1,&o->drop_first) || ++i==argc ||
                !integer(argv[i],DEMO_LINES-o->drop_first,&o->drop_count) ||
                !o->drop_count) return false;
        } else return false;
    }
    camera_settings *cam=&o->camera;
    if (o->raster && (!o->scene || o->preview)) return false;
    if (cam->projected && (!cam->linear || cam->focus_m)) return false;
    if ((cam->linear || cam->fps || o->frames) && o->scene!=SCENE_VIDEO) return false;
    if (!cam->lens && (cam->linear || cam->fps || cam->gain || cam->focus_m ||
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
    if ((o->preview || o->vhs.profile || o->flywheel) && !o->scene) return false;
    if (!o->vhs.profile && (o->vhs.instability>=0 || o->vhs.event_rate>=0)) return false;
    if (o->vhs.instability<0) o->vhs.instability=o->vhs.event_rate>=0 ? 1 : 0;
    if (o->vhs.event_rate<0) o->vhs.event_rate=o->vhs.instability ? 2.4 : 0;
    if (!o->vhs.instability && o->vhs.event_rate) return false;
    if (o->vhs.instability) o->flywheel=true;
    if ((o->vhs.compensate || o->vhs.chroma_2h || o->tape_seed_set || o->vhs.custom_dropouts ||
         o->tracking_set || o->vhs.scar.radius_mm) && !o->vhs.profile) return false;
    o->vhs.player_seed=o->seed;
    if (o->no_title && o->scene!=SCENE_50I && o->scene!=SCENE_25P) return false;
    if (o->scene) return !o->drop_count && (o->image!=NULL)==(o->scene==SCENE_IMAGE)
                         && (o->input!=NULL)==(o->scene==SCENE_REPLAY || o->scene==SCENE_VIDEO ||
                                               o->scene==SCENE_TAPE);
    return !(o->input && (o->image || o->drop_count));
}

typedef struct {
    dg_pal_line *lines;
    size_t count,capacity,colors;
    scope capture;
    bool fields,flywheel;
    double *playback;
    dg_vhs_trace *trace;
    size_t traces,trace_capacity;
} result;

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

static bool write_trace(const char *path,const result *res,bool comb) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool ok=fputs("sample,offset_samples,contact,switching,drop_first,drop_length,replaced",f)>=0;
    if (res->flywheel) ok=ok && fputs(",crease,slip,fade,sync_gain,burst_gain,burst_error_rad",f)>=0;
    ok=ok && fputs(",track,head_x_mm,head_y_mm,cross_um,overlap,scar_first,scar_length",f)>=0;
    ok=ok && fputs(",side_delta,side_overlap,main_rf,side_rf,mixed_rf,side_chroma",f)>=0;
    if (comb) ok=ok && fputs(",chroma_in,chroma_out,comb_samples",f)>=0;
    ok=ok && fputc('\n',f)!=EOF;
    for (size_t i=0;ok && i<res->traces;++i) {
        const dg_vhs_trace *t=res->trace+i;
        ok=fprintf(f,"%" PRIu64 ",%.6f,%.6f,%d,%u,%u,%u",t->start,t->offset,t->contact,
                   t->switching,t->first,t->length,t->replaced)>=0;
        if (res->flywheel) ok=ok && fprintf(f,",%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",t->crease,
            t->slip,t->fade,t->sync_gain,t->burst_gain,t->burst_error)>=0;
        ok=ok && fprintf(f,",%" PRIu32 ",%.9f,%.9f,%.6f,%.6f,%u,%u",t->track,
            t->x_mm,t->y_mm,t->cross_um,t->overlap,t->scar_first,t->scar_length)>=0;
        ok=ok && fprintf(f,",%d,%.9f,%.9f,%.9f,%.9f,%.9f",t->side_delta,t->side_overlap,
            t->main_rf,t->side_rf,t->mixed_rf,t->side_chroma)>=0;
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

static bool render(const options *o,const double *source,size_t length,result *res) {
    const double rs=o->loaded ? 37.5 : 0, r=o->sync_r, c=o->sync_c_pf*1e-12;
    double delay=ceil(DG_PAL_RATE*(r+rs)*c*log(2.0));
    if (!(delay>=1 && delay<=DG_PAL_MAX_LAG+1)) {
        fprintf(stderr,"Sync filter delay outside the receiver range (0..%d samples).\n",DG_PAL_MAX_LAG);
        return false;
    }
    unsigned lag=(unsigned)delay-1;
    dg_graph *g=dg_graph_create(DG_PAL_RATE);
    dg_pal_receiver *rx=dg_pal_receiver_create(lag);
    double *block=malloc(3*o->block*sizeof(*block));
    bool ok=false;
    if (!g || !rx || !block) goto done;
    if (o->flywheel) dg_pal_receiver_flywheel(rx,true);

    dg_node echo=dg_delay(g,DG_INPUT,DG_PAL_RATE/1000000);
    dg_node sum=dg_mix(g,DG_INPUT,1,echo,o->echo);
    dg_node noise=dg_noise(g,o->seed,o->noise);
    dg_node channel=dg_mix(g,sum,1,noise,1);
    // An ideal buffer isolates this optional channel filter from the receiver.
    if (o->channel_c_pf>0)
        channel=dg_lowpass_rc(g,channel,100,o->channel_c_pf*1e-12);
    // B is the capacitor voltage at the end of the interval. A uses
    // the charge present at its start. See docs/research/electronics/video.md.
    dg_node sync=dg_lowpass_rc(g,channel,r+rs,c);
    dg_node video=channel;
    if (o->loaded) {
        dg_node initial=dg_delay(g,sync,1);
        video=dg_mix(g,channel,r/(r+rs),initial,rs/(r+rs));
    }
    dg_probe taps[]={{channel,block},{video,block+o->block},{sync,block+2*o->block}};
    while (dg_graph_position(g)<length) {
        size_t start=(size_t)dg_graph_position(g);
        size_t n=length-start<o->block ? length-start : o->block;
        if (!dg_render(g,source+start,n,taps,3)) goto done;
        if (start<DG_PAL_H) {
            size_t bytes=(n<DG_PAL_H-start ? n : DG_PAL_H-start)*sizeof(double);
            memcpy(res->capture.channel+start,taps[0].samples,bytes);
            memcpy(res->capture.video+start,taps[1].samples,bytes);
            memcpy(res->capture.sync+start,taps[2].samples,bytes);
        }
        if (!dg_pal_decode(rx,taps[1].samples,taps[2].samples,n,collect,res)) goto done;
    }
    ok=true;
done:
    free(block);
    dg_pal_receiver_destroy(rx);
    dg_graph_destroy(g);
    return ok;
}

static bool write_lines(const char *path, const result *res) {
    static const char *const names[]={"no_burst","acquiring","color"};
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    bool ok=fputs("sample,burst_V,burst_rad,pal_sign,state",f)>=0;
    if (res->fields) ok=ok && fputs(",field,origin,phase_rad,line,row",f)>=0;
    if (res->flywheel) ok=ok && fputs(",h_sync,v_sync,h_error,v_error,expansion,saturation",f)>=0;
    ok=ok && fputc('\n',f)!=EOF;
    for (size_t i=0;ok && i<res->count;++i) {
        const dg_pal_line *l=&res->lines[i];
        ok=fprintf(f,"%" PRIu64 ",%.10g,%.12g,%d,%s",l->start,l->burst_v,l->burst_rad,
                   l->sign,names[l->state])>=0;
        if (res->fields) ok=ok && fprintf(f,",%u,%" PRIu64 ",%.12g,%u,%d",l->field,
            l->origin,l->phase_rad,l->number,dg_pal625_row(l->number-1))>=0;
        if (res->flywheel) ok=ok && fprintf(f,",%d,%d,%.6f,%.6f,%.6f,%.6f",l->h_sync,
            l->v_sync,l->h_error,l->v_error,l->expansion,l->saturation)>=0;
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
                                        end->origin-l->origin==DG_PAL_FIELD)) break;
        frame[dg_pal625_row(l->number-1)]=*l;
    }
    return frame;
}

static bool save(const options *o,const double *source,size_t length,const result *res) {
    if (mkdir(o->out,0777)!=0 && errno!=EEXIST) { perror(o->out); return false; }
    enum { IMAGE, LINES, SAMPLES, PLOT, SIGNAL, FIELDS, PLAYBACK, TRACE, FILE_COUNT };
    const char *files[FILE_COUNT]={"decoded.png","lines.csv","scope.csv","scope.svg","cvbs.f32","fields.png",
                                   "playback.f32","vhs.csv"};
    char paths[FILE_COUNT+DISPLAY_COUNT][4096];
    struct stat input;
    const char *original=o->input ? o->input : o->image;
    bool generated=!o->input || o->scene==SCENE_VIDEO;
    if (original && stat(original,&input)!=0) { perror(original); return false; }
    int total=FILE_COUNT+(o->preview ? DISPLAY_COUNT : 0);
    for (int i=0;i<total;++i) {
        if (i==FILE_COUNT+CRT_VIDEO && !o->crt_video) continue;
        if ((i==TRACE || i==PLAYBACK) && !res->playback) continue;
        if ((i==SIGNAL && !generated) || (i==FIELDS && !res->fields)) continue;
        const char *name=i<FILE_COUNT ? files[i] : display_names[i-FILE_COUNT];
        int n=snprintf(paths[i],sizeof paths[i],"%s/%s",o->out,name);
        if (n<0 || (size_t)n>=sizeof paths[i]) return false;
        struct stat dst;
        if (!original || stat(paths[i],&dst)!=0) continue;
        if (input.st_dev==dst.st_dev && input.st_ino==dst.st_ino) {
            fprintf(stderr,"Output would overwrite input: %s\n",original);
            return false;
        }
        for (size_t j=0;j<o->edit_count;++j) {
            const char *clip=o->edits[j].clip;
            struct stat st;
            if (clip && !stat(clip,&st) && st.st_dev==dst.st_dev && st.st_ino==dst.st_ino) {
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
                          !write_trace(paths[TRACE],res,o->vhs.chroma_2h))) return false;
    return write_lines(paths[LINES],res)
        && write_scope_csv(paths[SAMPLES],video,count,&res->capture)
        && write_scope_svg(paths[PLOT],video,count,&res->capture)
        && (!generated || write_signal(paths[SIGNAL],source,length));
}

int main(int argc,char **argv) {
    options opts={.out="degraded-out",.vhs={.tape_seed=1,.instability=-1,.event_rate=-1},
                  .camera={.device_seed=1,.source_height=DEMO_LINES},
                  .decay=1,.exposure=40,.block=257,.seed=1,.sync_r=620,.sync_c_pf=510};
    if (argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    opts.edits=calloc((size_t)argc,sizeof(*opts.edits));
    if (!opts.edits) return 1;
    if (!parse(&opts,argc,argv)) { free(opts.edits); usage(stderr); return 2; }
    struct stat file;
    if (opts.vhs_save && stat(opts.vhs_save,&file)==0) {
        fprintf(stderr,"VHS image already exists: %s\n",opts.vhs_save);
        free(opts.edits);
        return 1;
    }
    size_t length=(opts.scene ? DG_PAL_CYCLE : DEMO_LINES)*DG_PAL_H;
    double *source=opts.scene==SCENE_TAPE ? NULL :
                    opts.scene==SCENE_VIDEO ? video625(opts.input,opts.width,opts.height,&opts.camera,opts.frames,&length) :
                    opts.input ? read_signal(opts.input,&length) :
                    opts.scene ? generate625(opts.scene,!opts.no_title,opts.image,&opts.camera) :
                    generate(opts.image,opts.drop_first,opts.drop_count);
    result res={.fields=opts.scene!=SCENE_LINES,.flywheel=opts.flywheel};
    int status=1;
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
            fputs("VHS needs an identifiable PAL-03 recording.\n",stderr);
            goto done;
        }
        if (opts.scene==SCENE_REPLAY) {
            free(source);
            source=NULL;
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
    free(opts.edits);
    dg_vhs_destroy(tape);
    free(res.trace);
    free(res.playback);
    free(res.lines);
    free(source);
    return status;
}
