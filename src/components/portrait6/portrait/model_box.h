#ifndef PORTRAIT_MODEL_BOX_H
#define PORTRAIT_MODEL_BOX_H
#include <stdint.h>

enum { PORTRAIT_CENTER_X = 53, PORTRAIT_CENTER_Y = 35, PORTRAIT_CENTER_W = 422, PORTRAIT_CENTER_H = 282 };

struct portrait_view { int left, top, width, height; };
/* Reference view and transform into the live frame, Q14 around image center. */
struct portrait_roll { struct portrait_view view; int c,s,dx,dy; };
enum portrait_turn { portrait_upright, portrait_cw, portrait_inverted, portrait_ccw };

struct portrait_box {
    float x, y, right, bottom, eyes[4];
    uint32_t score;
};

#endif
