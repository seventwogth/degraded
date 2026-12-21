#ifndef DEGRADED_PREVIEW_H
#define DEGRADED_PREVIEW_H
#include "degraded/pal.h"

enum { CRT, QUANTIZED, BAYER, FLOYD, ASCII, TEXT, CRT_VIDEO, DISPLAY_COUNT };
extern const char *const display_names[DISPLAY_COUNT];
// View one woven frame and expose a phosphor screen over the end of the stream.
bool display(char paths[][4096],const dg_pal_line *frame,const dg_pal_line *lines,
             size_t count,size_t samples,double exposure_ms,double decay_ms,bool video);
#endif
