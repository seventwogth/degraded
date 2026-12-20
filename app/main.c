#include "degraded/signal.h"
#include "scope.h"
#include "source.h"

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    const char *out, *input, *image;
    unsigned block, drop_first, drop_count;
    uint32_t seed;
    double echo,noise,channel_c_pf,sync_r,sync_c_pf;
    bool loaded;
} options;

static void usage(FILE *f) {
    fputs("degraded [--image input.png | --input cvbs.f32] [--out DIR]\n"
          "         [--loaded] [--echo GAIN] [--noise PEAK_V] [--seed N]\n"
          "         [--channel-c-pf PF] [--sync-r OHMS] [--sync-c-pf PF]\n"
          "         [--block N] [--drop-burst FIRST COUNT]\n"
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

static bool parse(options *o,int argc,char **argv) {
    for (int i=1;i<argc;++i) {
        const char *key=argv[i];
        if (!strcmp(key,"--loaded")) { o->loaded=true; continue; }
        if (++i==argc || !*argv[i]) return false;
        const char *arg=argv[i];
        if (!strcmp(key,"--out")) o->out=arg;
        else if (!strcmp(key,"--input")) o->input=arg;
        else if (!strcmp(key,"--image")) o->image=arg;
        else if (!strcmp(key,"--echo")) {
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
            unsigned seed;
            if (!integer(arg,UINT32_MAX,&seed)) return false;
            o->seed=seed;
        } else if (!strcmp(key,"--drop-burst")) {
            if (!integer(arg,DEMO_LINES-1,&o->drop_first) || ++i==argc ||
                !integer(argv[i],DEMO_LINES-o->drop_first,&o->drop_count) ||
                !o->drop_count) return false;
        } else return false;
    }
    return !(o->input && (o->image || o->drop_count));
}

typedef struct {
    dg_pal_line *lines;
    size_t count,capacity,colors;
    scope capture;
} result;

static bool collect(void *context,const dg_pal_line *line) {
    result *res=context;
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
    bool ok=fputs("sample,burst_V,burst_rad,pal_sign,state\n",f)>=0;
    for (size_t i=0;ok && i<res->count;++i) {
        const dg_pal_line *l=&res->lines[i];
        ok=fprintf(f,"%" PRIu64 ",%.10g,%.12g,%d,%s\n",l->start,l->burst_v,l->burst_rad,
                   l->sign,names[l->state])>=0;
    }
    return fclose(f)==0 && ok;
}

static bool save(const options *o,const double *source,size_t length,const result *res) {
    if (mkdir(o->out,0777)!=0 && errno!=EEXIST) { perror(o->out); return false; }
    enum { IMAGE, LINES, SAMPLES, PLOT, SIGNAL, FILE_COUNT };
    const char *files[FILE_COUNT]={"decoded.png","lines.csv","scope.csv","scope.svg","cvbs.f32"};
    char paths[FILE_COUNT][4096];
    struct stat input;
    const char *original=o->input ? o->input : o->image;
    if (original && stat(original,&input)!=0) { perror(original); return false; }
    for (int i=0;i<FILE_COUNT;++i) {
        if (i==SIGNAL && o->input) continue;
        int n=snprintf(paths[i],sizeof paths[i],"%s/%s",o->out,files[i]);
        if (n<0 || (size_t)n>=sizeof paths[i]) return false;
        struct stat dst;
        if (original && stat(paths[i],&dst)==0 && input.st_dev==dst.st_dev &&
            input.st_ino==dst.st_ino) {
            fprintf(stderr,"Output would overwrite input: %s\n",original);
            return false;
        }
    }
    size_t count=length<DG_PAL_H ? length : DG_PAL_H;
    return write_png(paths[IMAGE],res->lines,res->count) && write_lines(paths[LINES],res)
        && write_scope_csv(paths[SAMPLES],source,count,&res->capture)
        && write_scope_svg(paths[PLOT],source,count,&res->capture)
        && (o->input || write_signal(paths[SIGNAL],source,length));
}

int main(int argc,char **argv) {
    options opts={.out="degraded-out",.block=257,.seed=1,.sync_r=620,.sync_c_pf=510};
    if (argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    if (!parse(&opts,argc,argv)) { usage(stderr); return 2; }
    size_t length=DEMO_LINES*DG_PAL_H;
    double *source=opts.input ? read_signal(opts.input,&length) :
                    generate(opts.image,opts.drop_first,opts.drop_count);
    result res={0};
    int status=1;
    if (!source) fputs("Cannot load or generate the source.\n",stderr);
    else if (!render(&opts,source,length,&res)) fputs("Render failed.\n",stderr);
    else if (!res.count) fputs("No complete PAL-01 lines found.\n",stderr);
    else if (!save(&opts,source,length,&res)) fputs("Cannot save output.\n",stderr);
    else {
        printf("%zu samples, %zu lines, %zu with color. Output: %s/decoded.png\n",
               length,res.count,res.colors,opts.out);
        status=0;
    }
    free(res.lines);
    free(source);
    return status;
}
