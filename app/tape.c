#include "degraded/tape.h"
#include "degraded/magnetic.h"
#include "degraded/audio.h"
#include "samples.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void usage(FILE *f) {
    fputs("degraded_tape IN.f32 RATE_HZ [--record DRIVE] [--encode] [--write GAIN BIAS CYCLES]\n"
          "degraded_tape --load IN.dgt\n"
          "              [[--at MM] (--erase PEAK CYCLES | --erase-mm LEN_MM PEAK CYCLES\n"
          "                         | --overdub IN.f32 GAIN BIAS CYCLES)]...\n"
          "              [--drop MM WIDTH_MM DEPTH]... [--tape-noise SEED PEAK] [--save OUT.dgt]\n"
          "              [--play OUT.f32 DRIVE [--head HEAD] [--emf | --eq 70|120]\n"
          "               [--amp-noise SEED PEAK] [--nr decode|filter]]...\n"
          "degraded_tape --field H.f32 M.f32 (one cell, sequential fields)\n"
          "DRIVE = MM_PER_S WOW_PERCENT WOW_HZ FLUTTER_PERCENT FLUTTER_HZ\n"
          "HEAD = GAP_UM SPACING_UM WIDTH_UM AZIMUTH_DEG (one playback only)\n"
          "GAIN and AC peaks are relative fields. CYCLES is a positive integer.\n"
          "Without --write the track is ideal. Magnetic passes share the recording grid.\n"
          "Use --at for a shorter overdub. --erase goes from there to the end.\n"
          "Only new tapes accept --drop and --tape-noise. --save requires magnetic tape.\n"
          "Default recording drive = 47.625 0 0 0 0. Depth is a fraction, 0 to 1.\n"
          "Specify --save or at least one --play. Mono float32 little endian. New files only.\n",f);
}

static bool numbers(char **args,double *values,size_t count) {
    for (size_t i=0;i<count;++i) {
        char *end;
        errno=0;
        values[i]=strtod(args[i],&end);
        if (errno || end==args[i] || *end || !isfinite(values[i])) return false;
    }
    return true;
}

// The field probe follows ONE cell through a sequence of externally supplied
// field samples, in contrast to the independent positions of an audio track.
static int field_probe(const char *input,const char *path) {
    size_t count;
    double *values=read_signal(input,&count);
    if (!values) return 1;
    dg_magnetic_cell cell={0};
    for (size_t i=0;i<count;++i) values[i]=dg_magnetic_step(&cell,values[i]);
    FILE *file=fopen(path,"wbx");
    bool ok=false;
    if (file) {
        ok=write_samples(file,values,count);
        if (fclose(file)) ok=false;
    } else perror(path);
    free(values);
    return ok ? 0 : 1;
}

typedef struct {
    const char *audio;
    double start,length,gain,peak;
    unsigned cycles;
    bool partial;
} exposure;

static bool parse_exposure(exposure *pass,char **args,bool erase) {
    double v[3]={0};
    if (!numbers(args,v+erase,erase ? 2 : 3) || v[1]<0 ||
        v[2]<1 || v[2]>UINT_MAX || floor(v[2])!=v[2]) return false;
    pass->gain=v[0];
    pass->peak=v[1];
    pass->cycles=(unsigned)v[2];
    return true;
}

static bool apply_pass(dg_tape *t,const exposure *e) {
    if (!e->audio) {
        double end=e->length ? e->start+e->length : dg_tape_length_mm(t);
        return dg_tape_erase(t,e->start,end,e->peak,e->cycles);
    }
    size_t n;
    double *x=read_signal(e->audio,&n);
    if (!x) return false;
    bool ok=(e->partial || n==dg_tape_count(t)) &&
            dg_tape_write(t,e->start,x,n,e->gain,e->peak,e->cycles);
    free(x);
    return ok;
}

static bool noise_args(char **args,uint32_t *seed,double *peak) {
    double v[2];
    if (!numbers(args,v,2) || v[0]<0 || v[0]>UINT32_MAX || floor(v[0])!=v[0] || v[1]<0)
        return false;
    *seed=(uint32_t)v[0];
    *peak=v[1];
    return true;
}

static bool drive(char **args,dg_transport *d) {
    double v[5];
    if (!numbers(args,v,5)) return false;
    *d=(dg_transport){v[0],{v[1]/100,v[2],0},{v[3]/100,v[4],0}};
    return true;
}

static bool play(dg_tape_player *p,dg_audio *stage,const char *path) {
    FILE *file=fopen(path,"wbx");
    if (!file) { perror(path); return false; }
    double block[4096];
    size_t n;
    bool ok=true;
    while ((n=dg_tape_read(p,block,NULL,4096))) {
        if (!dg_audio_process(stage,block,n) || !write_samples(file,block,n)) { ok=false; break; }
    }
    if (fclose(file)) ok=false;
    if (!ok) fprintf(stderr,"Failed to write %s\n",path);
    return ok;
}

static dg_audio *playback_stage(uint32_t rate,char **args,size_t argc,size_t *index) {
    size_t i=*index;
    dg_audio_settings o={0};
    if (i<argc && !strcmp(args[i],"--emf")) {
        o.readout=DG_EMF;
        ++i;
    } else if (i<argc && !strcmp(args[i],"--eq")) {
        if (argc-i<2) return NULL;
        if (!strcmp(args[i+1],"70")) o.readout=DG_EQ_70;
        else if (!strcmp(args[i+1],"120")) o.readout=DG_EQ_120;
        else return NULL;
        i+=2;
    }
    if (i<argc && !strcmp(args[i],"--amp-noise")) {
        if (argc-i<3 || !noise_args(args+i+1,&o.noise_seed,&o.noise_peak)) return NULL;
        i+=3;
    }
    if (i<argc && !strcmp(args[i],"--nr")) {
        if (argc-i<2) return NULL;
        if (!strcmp(args[i+1],"decode")) o.nr=DG_NR_DECODE;
        else if (!strcmp(args[i+1],"filter")) o.nr=DG_NR_FILTER;
        else return NULL;
        i+=2;
    }
    *index=i;
    return dg_audio_create(rate,&o);
}

static bool play_all(const dg_tape *tape,const char *save,char **args,size_t argc) {
    struct pass { dg_tape_player *player; dg_audio *stage; const char *path; };
    if (!argc && !save) { usage(stderr); return false; }
    struct pass *passes=calloc(1+argc/7,sizeof(*passes));
    if (!passes) return false;
    // Validate every drive and head before starting the first render.
    size_t count=0;
    bool ok=true;
    for (size_t i=0;i<argc;) {
        dg_transport deck;
        if (argc-i<7 || strcmp(args[i],"--play") || !drive(args+i+2,&deck)) {
            usage(stderr);
            ok=false;
            break;
        }
        const char *path=args[i+1];
        i+=7;
        dg_tape_head head={0};
        if (i<argc && !strcmp(args[i],"--head")) {
            double v[4];
            if (argc-i<5 || !numbers(args+i+1,v,4)) { usage(stderr); ok=false; break; }
            head=(dg_tape_head){v[0],v[1],v[2],v[3]};
            i+=5;
        }
        dg_audio *stage=playback_stage(dg_tape_rate(tape),args,argc,&i);
        if (!stage) { usage(stderr); ok=false; break; }
        dg_tape_player *p=dg_tape_player_create_with_head(tape,&deck,&head);
        if (!p) {
            dg_audio_destroy(stage);
            fprintf(stderr,"Could not prepare playback for %s. Check drive and head.\n",path);
            ok=false;
            break;
        }
        passes[count++]=(struct pass){p,stage,path};
    }
    if (ok && save && !dg_tape_save(tape,save)) {
        fprintf(stderr,"Cannot save %s. Use a new path and a magnetic recording.\n",save);
        ok=false;
    }
    for (size_t i=0;i<count;++i) {
        if (ok) ok=play(passes[i].player,passes[i].stage,passes[i].path);
        dg_audio_destroy(passes[i].stage);
        dg_tape_player_destroy(passes[i].player);
    }
    free(passes);
    return ok;
}

int main(int argc,char **argv) {
    if (argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    if (argc==4 && !strcmp(argv[1],"--field")) return field_probe(argv[2],argv[3]);
    if (argc<3) { usage(stderr); return 2; }
    bool loading=!strcmp(argv[1],"--load");
    double rate=0,start=0,noise=0;
    uint32_t seed=0;
    dg_transport record={.mm_per_s=47.625};
    dg_tape *tape=NULL;
    int i=3,status=2;
    size_t edits=0,drops=0;
    exposure *ops=calloc(1+(size_t)argc/3,sizeof(*ops));
    dg_tape_defect *marks=calloc(1+(size_t)argc/4,sizeof(*marks));
    if (!ops || !marks) { status=1; goto done; }
    bool magnetic=loading,partial=false,encode=false;
    exposure first={0};
    if (!loading) {
        if (!numbers(argv+2,&rate,1) || rate<1 || rate>UINT32_MAX || floor(rate)!=rate)
            goto done;
        if (i<argc && !strcmp(argv[i],"--record")) {
            if (argc-i<6 || !drive(argv+i+1,&record)) goto done;
            i+=6;
        }
        if (i<argc && !strcmp(argv[i],"--encode")) { encode=true; ++i; }
        if (i<argc && !strcmp(argv[i],"--write")) {
            if (argc-i<4 || !parse_exposure(&first,argv+i+1,false)) goto done;
            magnetic=true;
            i+=4;
        }
    }
    while (magnetic && i<argc) {
        if (!strcmp(argv[i],"--at")) {
            if (argc-i<3 || !numbers(argv+i+1,&start,1) || start<0) goto done;
            partial=true;
            i+=2;
            if (strcmp(argv[i],"--erase") && strcmp(argv[i],"--erase-mm") &&
                strcmp(argv[i],"--overdub")) goto done;
        }
        exposure e={.start=start,.partial=partial};
        if (!strcmp(argv[i],"--overdub")) {
            if (argc-i<5 || !parse_exposure(&e,argv+i+2,false)) goto done;
            e.audio=argv[i+1];
            i+=5;
        } else if (!strcmp(argv[i],"--erase") || !strcmp(argv[i],"--erase-mm")) {
            bool span=!strcmp(argv[i],"--erase-mm");
            if (argc-i<3+span || (span && (!numbers(argv+i+1,&e.length,1) || e.length<=0)) ||
                !parse_exposure(&e,argv+i+1+span,true)) goto done;
            i+=3+span;
        } else break;
        ops[edits++]=e;
    }
    while (!loading && i<argc && !strcmp(argv[i],"--drop")) {
        double v[3];
        if (argc-i<4 || !numbers(argv+i+1,v,3)) goto done;
        marks[drops++]=(dg_tape_defect){v[0],v[1],v[2]};
        i+=4;
    }
    if (!loading && i<argc && !strcmp(argv[i],"--tape-noise")) {
        if (argc-i<3 || !noise_args(argv+i+1,&seed,&noise)) goto done;
        i+=3;
    }
    const char *save=NULL;
    if (i<argc && !strcmp(argv[i],"--save")) {
        if (!magnetic || argc-i<2) goto done;
        save=argv[i+1];
        i+=2;
    }
    if (i==argc && !save) goto done;
    status=1;
    if (loading) {
        tape=dg_tape_load(argv[2]);
        if (!tape) { fprintf(stderr,"Cannot read tape image %s\n",argv[2]); goto done; }
    } else {
        size_t n;
        double *x=read_signal(argv[1],&n);
        if (!x) goto done;
        if (encode) {
            dg_audio_settings o={.nr=DG_NR_ENCODE};
            dg_audio *stage=dg_audio_create((uint32_t)rate,&o);
            bool encoded=dg_audio_process(stage,x,n);
            dg_audio_destroy(stage);
            if (!encoded) { free(x); goto done; }
        }
        tape=magnetic ? dg_tape_blank((uint32_t)rate,n,&record,marks,drops)
                      : dg_tape_record((uint32_t)rate,x,n,&record,marks,drops);
        bool ok=tape && (!magnetic || dg_tape_write(tape,0,x,n,first.gain,first.peak,first.cycles));
        free(x);
        if (!ok || (noise && !dg_tape_add_noise(tape,seed,noise))) {
            fputs("Could not record tape. Check drive, field and defect positions.\n",stderr);
            goto done;
        }
    }
    for (size_t j=0;j<edits;++j) {
        if (!apply_pass(tape,ops+j)) {
            fprintf(stderr,"Edit %zu failed. Check the interval and sample count.\n",j+1);
            goto done;
        }
    }
    status=play_all(tape,save,argv+i,(size_t)(argc-i)) ? 0 : 1;
done:
    if (status==2) usage(stderr);
    free(marks);
    free(ops);
    dg_tape_destroy(tape);
    return status;
}
