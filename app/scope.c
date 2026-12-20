#include "scope.h"

#include <math.h>
#include <stdio.h>

bool write_scope_csv(const char *path,const double *source,size_t count,const scope *s) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    fputs("sample,time_us,source_V,channel_V,video_V,sync_V\n",f);
    for (size_t i=0;i<count;++i)
        fprintf(f,"%zu,%.9f,%.10g,%.10g,%.10g,%.10g\n",i,1e6*i/DG_PAL_RATE,
                source[i],s->channel[i],s->video[i],s->sync[i]);
    bool ok=!ferror(f);
    return fclose(f)==0 && ok;
}

enum { LEFT=80, WIDTH=960, HEIGHT=240 };

static void panel(FILE *f,int top,int us,int divisions,int rows,double step,
                  const double *traces[],size_t count) {
    // Use fixed axes across runs. CSV preserves voltages outside the visible range.
    double scale=HEIGHT/(rows*step);
    double zero=top+HEIGHT-0.4*scale;
    fprintf(f,"<clipPath id=\"p%d\"><rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\"/></clipPath>\n",
            top,LEFT,top,WIDTH,HEIGHT);
    for (int i=0;i<=divisions;++i) {
        int x=LEFT+WIDTH*i/divisions;
        fprintf(f,"<path d=\"M%d %dv%d\" stroke=\"#314658\"/>"
                  "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\">%d</text>\n",
                x,top,HEIGHT,x,top+HEIGHT+23,us*i/divisions);
    }
    for (int i=0;i<=rows;++i) {
        int y=top+HEIGHT-HEIGHT*i/rows;
        fprintf(f,"<path d=\"M%d %dh%d\" stroke=\"%s\"/>"
                  "<text x=\"%d\" y=\"%d\" text-anchor=\"end\">%.1f</text>\n",
                LEFT,y,WIDTH,fabs(zero-y)<0.5 ? "#7892a6" : "#314658",LEFT-12,y+5,i*step-0.4);
    }
    fprintf(f,"<g clip-path=\"url(#p%d)\" fill=\"none\" stroke-linejoin=\"round\">\n"
              "<path d=\"M%d %.2fh%d\" stroke=\"#ff9986\" stroke-dasharray=\"6 5\"/>\n",
            top,LEFT,zero+0.15*scale,WIDTH);
    const char *colors[]={"#a1afc6","#56e4d2","#ffcb73"};
    size_t span=(size_t)us*(DG_PAL_RATE/1000000);
    for (int k=0;k<3;k++) {
        fprintf(f,"<polyline stroke=\"%s\" stroke-width=\"1.6\" points=\"",colors[k]);
        for (size_t i=0;i<count && i<=span;++i) {
            double v=fmin(2,fmax(-1,traces[k][i]));
            fprintf(f,"%.2f,%.2f ",LEFT+(double)i*WIDTH/span,zero-v*scale);
        }
        fputs("\"/>\n",f);
    }
    fputs("</g>\n",f);
}

bool write_scope_svg(const char *path,const double *source,size_t count,const scope *s) {
    FILE *f=fopen(path,"w");
    if (!f) { perror(path); return false; }
    const double *traces[]={source,s->video,s->sync};
    fputs("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1100\" height=\"688\" "
          "font-family=\"sans-serif\" font-size=\"15\" fill=\"#dce9f5\">\n"
          "<title>Degraded · Напряжения на входе PAL-приёмника</title>\n"
          "<rect width=\"100%\" height=\"100%\" fill=\"#101e2c\"/>\n"
          "<text x=\"32\" y=\"37\" font-size=\"19\">Первые 64 мкс · В</text>\n"
          "<text x=\"340\" y=\"37\" fill=\"#a1afc6\">Источник</text>\n"
          "<text x=\"485\" y=\"37\" fill=\"#56e4d2\">A · Видео</text>\n"
          "<text x=\"630\" y=\"37\" fill=\"#ffcb73\">B · Синхронизация</text>\n"
          "<text x=\"875\" y=\"37\" fill=\"#ff9986\">Порог −0,15 В</text>\n"
          "<text x=\"32\" y=\"378\" font-size=\"19\">Первые 10 мкс · В</text>\n"
          "<text x=\"1057\" y=\"327\">мкс</text><text x=\"1057\" y=\"667\">мкс</text>\n",f);
    panel(f,64,64,8,8,0.2,traces,count);
    panel(f,404,10,10,6,0.1,traces,count);
    fputs("</svg>\n",f);
    bool ok=!ferror(f);
    return fclose(f)==0 && ok;
}
