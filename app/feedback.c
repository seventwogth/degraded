#include "feedback.h"
#include "lens.h"

#include <math.h>
#include <stdlib.h>

enum { W=DG_CRT_WIDTH, H=DG_PAL_ROWS, S=CCD_COLS, LUT=16384 };
static const double cx=(W-1)*.5, cy=(H-1)*.5;

struct feedback {
    dg_crt *crt;
    float *history;
    unsigned delay,slot;
    double linear[256];
    uint8_t code[LUT+1];
};

feedback *feedback_create(unsigned delay,double exposure,double decay) {
    if (delay<1 || delay>25) return NULL;
    feedback *f=calloc(1,sizeof(*f));
    if (!f) return NULL;
    f->crt=dg_crt_create(exposure,decay);
    f->delay=delay;
    f->history=calloc((size_t)delay*DG_CRT_BYTES,sizeof(float));
    if (!f->crt || !f->history) { feedback_destroy(f); return NULL; }
    for (int i=0;i<256;i++) f->linear[i]=pow(i/255.,2.2);
    for (int i=0;i<=LUT;i++) f->code[i]=(uint8_t)round(255*pow(i/(double)LUT,1/2.2));
    return f;
}

void feedback_destroy(feedback *f) {
    if (!f) return;
    dg_crt_destroy(f->crt);
    free(f->history);
    free(f);
}

// Inverse map in square screen pixels. A positive angle turns clockwise.
static void inverse(loop_settings s,double *a,double *b) {
    double angle=s.angle*(3.141592653589793/180);
    *a=cos(angle)/s.zoom;
    *b=sin(angle)/s.zoom;
}

// Light outside the CRT face is zero. Bilinear reconstruction represents
// a tent-shaped photosite aperture on the return camera.
static void expose(const float *light,double x,double y,double *out) {
    out[0]=out[1]=out[2]=0;
    if (x<=-1 || x>=W || y<=-1 || y>=H) return;
    int left=(int)floor(x), top=(int)floor(y);
    double dx=x-left,dy=y-top;
    for (int j=0;j<2;j++) for (int i=0;i<2;i++) {
        if (left+i<0 || left+i>=W || top+j<0 || top+j>=H) continue;
        const float *p=light+3*((top+j)*W+left+i);
        double w=(i ? dx : 1-dx)*(j ? dy : 1-dy);
        for (int c=0;c<3;c++) out[c]+=w*p[c];
    }
}

static void combine(feedback *f,const float *light,dg_pal_line *line,loop_settings s) {
    int y=dg_pal625_row(line->number-1);
    if (y<0) return;
    double sites[S][3],a,b;
    inverse(s,&a,&b);
    for (int i=0;i<S;i++) {
        double x=(i+.5)*W/S-.5-cx;
        expose(light,cx+a*x+b*(y-cy),cy-b*x+a*(y-cy),sites[i]);
    }
    for (int x=0;x<DG_PAL_WIDTH;x++) {
        double pos=fmax(0,(x+.5)*S/DG_PAL_WIDTH-.5);
        int i=(int)pos,j=i+1<S ? i+1 : i;
        for (int c=0;c<3;c++) {
            uint8_t *p=&line->rgb[3*x+c];
            double v=sites[i][c]+(pos-i)*(sites[j][c]-sites[i][c]);
            double charge=s.gain*fmax(0,v-s.black);
            // The return sensor rolls off highlights before the RGB mixer.
            if (charge>.70) charge=1-.30*exp((.70-charge)/.30);
            if (charge==0 && s.input==1) continue;
            double total=s.input*f->linear[*p]+charge;
            *p=f->code[(int)(fmin(1,total)*LUT+.5)];
        }
    }
}

bool feedback_field(feedback *f,dg_pal_line *lines,size_t n,loop_settings s,
                    uint8_t *pixels,double *mean) {
    if (!f || (!lines && n) || !pixels ||
        !(s.gain>=0 && s.gain<=5 && s.input>=0 && s.input<=2 && s.black>=0 && s.black<=1 &&
          s.zoom>=.25 && s.zoom<=4 && fabs(s.angle)<=360)) return false;
    float *light=f->history+(size_t)f->slot*DG_CRT_BYTES;
    if (s.gain || s.input!=1)
        for (size_t i=0;i<n;i++) combine(f,light,lines+i,s);
    // Read the entire old exposure before reusing its slot for this field.
    if (!dg_crt_field_light(f->crt,lines,n,pixels,light)) return false;
    if (mean) {
        double sum=0;
        for (int i=0;i<DG_CRT_BYTES;i+=3)
            sum+=.299*light[i]+.587*light[i+1]+.114*light[i+2];
        *mean=sum/(W*H);
    }
    f->slot=(f->slot+1)%f->delay;
    return true;
}
