// Interline CCD column leakage for a static scene (onsemi AND9184/D).
// Unit signal is saturation. The clock period stays fixed across exposures.
#include <math.h>
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <stdint.h>

enum { W=320, H=240, CASES=3 };
static const double ratio=.001; // illustrative Vsmear/Vspot, 10% height
static const double flux[CASES]={1,100,100};
static const double shutter[CASES]={1,1,.01};
static double source[H][W];
static uint8_t preview[H][CASES*W];

static void spot(int cx,int cy,int height) {
    for (int y=cy-height/2; y<cy+height/2; ++y)
        for (int x=cx-8; x<cx+8; ++x)
            source[y][x]=.7;
}

int main(void) {
#ifdef _WIN32
    if (_setmode(_fileno(stdout),_O_BINARY)==-1) return 1;
#endif
    spot(100,100,24);
    spot(220,140,6);
    fprintf(stderr,"panel,x,flux,shutter,direct,leakage,peak\n");
    for (int k=0; k<CASES; ++k) {
        for (int x=0; x<W; ++x) {
            double sum=0, peak=0;
            for (int y=0; y<H; ++y) {
                sum+=source[y][x];
                peak=fmax(peak,source[y][x]);
            }
            // At full integration the reference spot includes leakage too.
            double leak=(ratio/(1-ratio))*flux[k]*sum/(.1*H);
            double gain=flux[k]*shutter[k];
            for (int y=0; y<H; ++y) {
                double v=fmin(1,source[y][x]*gain+leak);
                preview[y][k*W+x]=(uint8_t)lround(255*sqrt(v));
            }
            if (x==100 || x==220)
                fprintf(stderr,"%d,%d,%g,%g,%.12g,%.12g,%.12g\n",k,x,flux[k],
                        shutter[k],peak*gain,leak,fmin(1,peak*gain+leak));
        }
    }
    printf("P5\n%d %d\n255\n",CASES*W,H);
    if (fwrite(preview,1,sizeof preview,stdout)!=sizeof preview) return 1;
    return ferror(stderr) || ferror(stdout) || fflush(stdout)!=0;
}
