/* SPDX-License-Identifier: AGPL-3.0-only */
#pragma once

/* A change in the correction angle rotates sensor coordinates the other way. */
static void turn_offset(int x, int y, unsigned delta, int *rx, int *ry)
{
    if (delta == 1) { *rx=y; *ry=-x; }
    else if (delta == 3) { *rx=-y; *ry=x; }
    else { *rx=-x; *ry=-y; }
}

static float turn_match(const struct pattern *p, const uint8_t *frame,
                       int from_x, int from_y, int to_x, int to_y, unsigned delta)
{
    if (p->energy<T_N*T_N*12)
        return 0;
    int sum=0, squared=0, dot=0;
    for (int j=0; j<TY; ++j)
        for (int i=0; i<TX; ++i) {
            int x,y;
            turn_offset(p->x+p->xs[i]-from_x,p->y+p->ys[j]-from_y,delta,&x,&y);
            x+=to_x;
            y+=to_y;
            if ((unsigned)x>=FRAME_WIDTH || (unsigned)y>=FRAME_HEIGHT)
                return 0;
            int v=frame[y*FRAME_WIDTH+x];
            sum+=v;
            squared+=v*v;
            dot+=v*p->pixels[j*TX+i];
        }
    const int energy=T_N*squared-sum*sum, cov=T_N*dot-sum*p->sum;
    if (energy<T_N*T_N*8 || cov<=0)
        return 0;
    return (float)cov/sqrtf((float)p->energy*energy);
}

static bool search_turn_patch(const uint8_t *frame, const struct face_template *entry,
                              int from_x, int from_y, unsigned delta, struct eye_box *box, float *quality)
{
    enum { TURN_RADIUS=6, TURN_STEP=2 };
    const int x=box->x+box->w/2, y=box->y+box->h/2;
    int peak_x=x,peak_y=y;
    float peak=.70f;
    for (int dy=-TURN_RADIUS; dy<=TURN_RADIUS; dy+=TURN_STEP)
        for (int dx=-TURN_RADIUS; dx<=TURN_RADIUS; dx+=TURN_STEP) {
            const float shape=turn_match(&entry->appearance,frame,from_x,from_y,x+dx,y+dy,delta);
            if (shape>peak) {
                peak=shape;
                peak_x=x+dx;
                peak_y=y+dy;
            }
        }
    if (peak==.70f)
        return false;

    bool found=false;
    for (int dy=-1; dy<=1; ++dy)
        for (int dx=-1; dx<=1; ++dx) {
            const int cx=peak_x+dx, cy=peak_y+dy;
            const struct eye_box refined={cx-box->w/2,cy-box->h/2,box->w,box->h};
            if (!eye_box_in_frame(refined,FRAME_WIDTH,FRAME_HEIGHT))
                continue;
            const float outer=turn_match(&entry->appearance,frame,from_x,from_y,cx,cy,delta);
            if (outer<.88f || outer<=*quality)
                continue;
            const float detail=turn_match(&entry->detail,frame,from_x,from_y,cx,cy,delta);
            if (detail<=*quality)
                continue;
            *quality=outer<detail ? outer : detail;
            *box=refined;
            found=true;
        }
    return found;
}

/* Compare both old face templates at the previous center and at its predicted
 * position after a camera roll. This only schedules a model check. */
static bool rotated_anchor(const uint8_t *frame, const struct face_template *entry,
                           enum portrait_turn prior, struct eye_box *anchor, enum portrait_turn *turn)
{
    const struct eye_box old=as_eye_box(entry->box);
    const int x=old.x+old.w/2, y=old.y+old.h/2;
    const int last_x=x+entry->dx, last_y=y+entry->dy;
    float best=.86f;
    bool found=false;
    for (unsigned delta=1; delta<=3; ++delta) {
        int roll_x,roll_y;
        turn_offset(last_x-FRAME_WIDTH/2,last_y-FRAME_HEIGHT/2,delta,&roll_x,&roll_y);
        roll_x+=FRAME_WIDTH/2;
        roll_y+=FRAME_HEIGHT/2;
        const int w=(delta&1) ? old.h : old.w, h=(delta&1) ? old.w : old.h;
        struct eye_box positions[]={{last_x-w/2,last_y-h/2,w,h},{roll_x-w/2,roll_y-h/2,w,h}};
        const unsigned count=eye_abs(last_x-roll_x)+eye_abs(last_y-roll_y)>4 ? 2 : 1;
        for (unsigned i=0; i<count; ++i) {
            if (!search_turn_patch(frame,entry,x,y,delta,&positions[i],&best))
                continue;
            *anchor=positions[i];
            *turn=(enum portrait_turn)((prior+delta)&3);
            found=true;
            if (best>=.97f)
                return true;
        }
    }
    return found;
}
