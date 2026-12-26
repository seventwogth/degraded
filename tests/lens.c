#include "lens.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); exit(1); \
} } while (0)

enum { W=1280, H=720 };
static uint8_t scene[H][W][3];
static sensor_plane light;

static void project(double focus,double n) {
    camera_settings settings={.lens=true,.focus_m=focus,.f_number=n};
    lens *optics=lens_create(W,H,&settings);
    CHECK(optics && lens_project(optics,(const uint8_t *)scene,light));
    lens_destroy(optics);
}

static double centroid(int c) {
    double energy=0,moment=0;
    for (int y=0;y<CCD_ROWS;++y) for (int x=0;x<CCD_COLS;++x) {
        energy+=light[y][x][c];
        moment+=x*light[y][x][c];
    }
    return moment/energy;
}

int main(void) {
    memset(scene,255,sizeof(scene));
    project(3,2);
    double center=light[288][250][1], side=light[288][0][1];
    CHECK(center>.995 && center<1);
    CHECK(side/center>.69 && side/center<.72);
    CHECK(fabs(side-light[287][499][1])<1e-10);
    project(3,4);
    printf("f/2 %.8f, f/4 %.8f, edge/center %.8f\n",center,light[288][250][1],side/center);
    CHECK(fabs(center/light[288][250][1]-4)<1e-5);

    // A bright bar outside the 960-pixel crop. The nearest white
    // pixel is more than five core sigmas outside the left boundary.
    memset(scene,0,sizeof(scene));
    for (int y=300;y<420;++y) memset(scene[y]+124,255,3*24);
    project(3,2);
    printf("off-axis bar: %.8f at x=0, %.8f at x=20\n",light[288][0][1],light[288][20][1]);
    CHECK(light[288][0][1]>.002 && light[288][0][1]<.02);
    CHECK(light[288][20][1]<light[288][0][1]/10 && light[288][250][1]==0);

    memset(scene,0,sizeof(scene));
    for (int y=358;y<362;++y) memset(scene[y]+958,255,3*4);
    project(3,2);
    double red=centroid(0),blue=centroid(2);
    CHECK(red>centroid(1) && centroid(1)>blue);
    CHECK(red-blue>.3 && red-blue<.5);
    double peak=light[288][416][1];
    camera_settings reduced={.lens=true,.focus_m=3,.f_number=2,.source_height=360};
    lens *small=lens_create(W,H,&reduced);
    CHECK(small && lens_project(small,(const uint8_t *)scene,light));
    CHECK(fabs(centroid(0)-red)<.05);
    // At this exact 2:1 ratio, the centre lands halfway between two
    // rows. Match PAL-02 by interpolating codes before conversion to light.
    for (int y=0;y<H;++y) memset(scene[y],y%2 ? 255 : 0,sizeof(scene[y]));
    CHECK(lens_project(small,(const uint8_t *)scene,light));
    CHECK(fabs(light[288][250][1]/center-pow(.5,2.2))<1e-6);
    memset(scene,255,sizeof(scene));
    CHECK(lens_project(small,(const uint8_t *)scene,light));
    CHECK(fabs(light[288][250][1]-center)<1e-6);
    CHECK(fabs(light[288][0][1]-side)<1e-6);
    lens_destroy(small);

    // Only the two rows bracketing each centre can influence the lens.
    // White lines between those samples must disappear completely.
    reduced.source_height=256;
    small=lens_create(W,H,&reduced);
    for (int j=0;j<256;++j) {
        int top=(int)((j+.5)*H/256-.5);
        memset(scene[top],0,sizeof(scene[top]));
        memset(scene[top+1],0,sizeof(scene[top+1]));
    }
    CHECK(small && lens_project(small,(const uint8_t *)scene,light));
    for (int y=0;y<CCD_ROWS;++y) CHECK(light[y][250][1]==0);
    lens_destroy(small);

    memset(scene,0,sizeof(scene));
    for (int y=358;y<362;++y) memset(scene[y]+958,255,3*4);
    project(.16,2);
    double soft=0;
    for (int x=0;x<CCD_COLS;++x) soft=fmax(soft,light[288][x][1]);
    printf("R-B %.5f sites, focused %.6f, defocused peak %.6f\n",red-blue,peak,soft);
    CHECK(soft>0 && soft<peak/3);

    // An external renderer already projected this point. Do not change
    // its scale or apply the planar emitter's defocus a second time.
    camera_settings rendered={.lens=true,.projected=true,.focus_m=.16,.f_number=2};
    lens *optics=lens_create(W,H,&rendered);
    CHECK(optics && lens_project(optics,(const uint8_t *)scene,light));
    CHECK(fabs(centroid(0)-red)<.01);
    CHECK(fabs(light[288][416][1]/peak-1)<.005);
    memset(scene,255,sizeof(scene));
    CHECK(lens_project(optics,(const uint8_t *)scene,light));
    CHECK(fabs(light[288][250][1]-1)<.0001);
    lens_destroy(optics);

    // Two highlights on different planes must exchange sharpness as
    // the focus moves. Constant radiance must survive partial coverage.
    static uint8_t depth[H][W][2];
    for (int y=0;y<H;y++) memset(depth[y],255,W);
    camera_settings rack={.lens=true,.depth="test",.depth_near_m=.1,.depth_far_m=12,.f_number=2};
    optics=lens_create(W,H,&rack);
    CHECK(optics && !lens_project(optics,(const uint8_t *)scene,light));
    const uint8_t *rgb=(const uint8_t *)scene,*z=(const uint8_t *)depth;
    CHECK(!lens_project_depth(optics,rgb,NULL,3,light));
    CHECK(!lens_project_depth(optics,rgb,z,NAN,light));
    CHECK(lens_project_depth(optics,rgb,z,.1,light));
    CHECK(fabs(light[288][250][1]-center)<1e-6);
    memset(scene,0,sizeof(scene));
    for (int y=358;y<362;y++) {
        memset(scene[y]+398,255,12);
        memset(scene[y]+878,255,12);
    }
    CHECK(lens_project_depth(optics,rgb,z,.1,light));
    double near=light[288][125][1],far=light[288][375][1];
    CHECK(near>3*far && far>0);
    CHECK(lens_project_depth(optics,rgb,z,12,light));
    CHECK(light[288][125][1]<near/3 && light[288][375][1]>far*3);
    lens_destroy(optics);
    return 0;
}
