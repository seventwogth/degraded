#ifndef DEGRADED_SOURCE_H
#define DEGRADED_SOURCE_H

#include "lens.h"
#include "sampling.h"

typedef enum { SCENE_LINES, SCENE_50I, SCENE_25P, SCENE_BLACK, SCENE_IMAGE, SCENE_REPLAY, SCENE_VIDEO } scene625;
double *video625(const char *path,unsigned width,unsigned height,const camera_settings *settings,
                 unsigned max_frames,size_t *length);
double *camera_photo(const uint8_t *pixels,unsigned width,unsigned height,const camera_settings *settings);
static inline int photo_frames(const camera_settings *s) {
    return s->sensor_noise || s->drift ? DG_PAL_CYCLE/625 : 1;
}
double *generate625(scene625 scene,bool title,const char *path,const camera_settings *settings);
double *generate(const char *image_path, unsigned drop_first, unsigned drop_count);
double *read_signal(const char *path, size_t *length);
bool write_signal(const char *path, const double *samples, size_t count);
bool write_png(const char *path, const dg_pal_line *lines, size_t height);

#endif
