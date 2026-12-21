/* SPDX-License-Identifier: AGPL-3.0-only */
/* Offline search using the same fixed-point operators as the 32x32 eye build. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "model_box.h"
#include "search_kernels.h"
#include "search_weights.h"

#if defined(PORTRAIT_CAMERA_LIBRARY) && defined(PORTRAIT_CENTER)
#include "camera/snapshot.h"
#endif

#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif

enum {
    AF_WIDTH = 528, AF_HEIGHT = 352, FRAME_BYTES = AF_WIDTH * AF_HEIGHT * 3 / 2,
#ifdef PORTRAIT_CENTER
    READ_WIDTH = PORTRAIT_CENTER_W, LEFT_SRC = PORTRAIT_CENTER_X,
    READ_HEIGHT = PORTRAIT_CENTER_H, TOP_SRC = PORTRAIT_CENTER_Y,
#elif defined(PORTRAIT_STRIP)
    READ_WIDTH = AF_WIDTH, LEFT_SRC = 0,
    READ_HEIGHT = 282, TOP_SRC = (AF_HEIGHT - READ_HEIGHT) / 2,
#else
    READ_WIDTH = AF_WIDTH, LEFT_SRC = 0,
    READ_HEIGHT = AF_HEIGHT, TOP_SRC = 0,
#endif
#if defined(PORTRAIT_STRETCH) || defined(PORTRAIT_STRIP) || defined(PORTRAIT_CENTER)
    FIT_WIDTH = SEARCH_W, FIT_HEIGHT = SEARCH_H,
#else
    FIT_WIDTH = SEARCH_W * AF_HEIGHT <= SEARCH_H * AF_WIDTH ? SEARCH_W :
                (SEARCH_H * AF_WIDTH + AF_HEIGHT / 2) / AF_HEIGHT,
    FIT_HEIGHT = SEARCH_W * AF_HEIGHT <= SEARCH_H * AF_WIDTH ?
                 (SEARCH_W * AF_HEIGHT + AF_WIDTH / 2) / AF_WIDTH : SEARCH_H,
#endif
    LEFT_PAD = (SEARCH_W - FIT_WIDTH) / 2, TOP_PAD = (SEARCH_H - FIT_HEIGHT) / 2,
    INPUT_BYTES = SEARCH_W * SEARCH_H * 3, FACE_LIMIT = 10,
    CANDIDATES = 21 * (SEARCH_W / 32) * (SEARCH_H / 32)
};

static const struct portrait_view default_view = {LEFT_SRC, TOP_SRC, READ_WIDTH, READ_HEIGHT};

struct portrait_search {
    _Alignas(16) int8_t input[INPUT_BYTES], arena[SEARCH_ARENA];
    struct portrait_box candidates[CANDIDATES];
};

API void *portrait_alloc(void)
{
    return calloc(1, sizeof(struct portrait_search));
}

API void portrait_free(void *context)
{
    free(context);
}

static inline void write_pixel(int8_t *dst, int luma, const uint8_t *uv)
{
    const int cb = uv[0] - 128, cr = uv[1] - 128;
    dst[0] = (int8_t)(eye_limit((luma * 16384 + 29032 * cb + 8192) >> 14, 0, 255) - 128);
    dst[1] = (int8_t)(eye_limit((luma * 16384 - 5638 * cb - 11700 * cr + 8192) >> 14, 0, 255) - 128);
    dst[2] = (int8_t)(eye_limit((luma * 16384 + 22970 * cr + 8192) >> 14, 0, 255) - 128);
}

static inline void input_rows(const struct portrait_view *view, int row, int *first, int *second, int *chroma)
{
    *first = view->top + (4 * row + 1) * view->height / (4 * FIT_HEIGHT);
    *second = view->top + (4 * row + 3) * view->height / (4 * FIT_HEIGHT);
    *chroma = AF_HEIGHT + (view->top + (2 * row + 1) * view->height / (2 * FIT_HEIGHT)) / 2;
}

/* Four luma samples per cell reduce downsampling noise. Chroma is already 4:2:0. */
static void portrait_input_view(const uint8_t *frame, int8_t *input, const struct portrait_view *view)
{
    int x0[FIT_WIDTH], x1[FIT_WIDTH], xu[FIT_WIDTH];
    for (int x = 0; x < FIT_WIDTH; ++x) {
        x0[x] = view->left + (4 * x + 1) * view->width / (4 * FIT_WIDTH);
        x1[x] = view->left + (4 * x + 3) * view->width / (4 * FIT_WIDTH);
        xu[x] = (view->left + (2 * x + 1) * view->width / (2 * FIT_WIDTH)) & ~1;
    }
    memset(input, 0, INPUT_BYTES);
    for (int y = 0; y < FIT_HEIGHT; ++y) {
        int y0,y1,yu;
        input_rows(view, y, &y0, &y1, &yu);
        const uint8_t *a = frame + y0 * AF_WIDTH, *b = frame + y1 * AF_WIDTH;
        const uint8_t *uv = frame + yu * AF_WIDTH;
        int8_t *dst = input + ((y + TOP_PAD) * SEARCH_W + LEFT_PAD) * 3;
        for (int x = 0; x < FIT_WIDTH; ++x) {
            const int luma = (a[x0[x]] + a[x1[x]] + b[x0[x]] + b[x1[x]] + 2) >> 2;
            write_pixel(dst, luma, uv + xu[x]);
            dst += 3;
        }
    }
}

#ifdef PORTRAIT_FACE_RECALL
/* Sample the rotated grid directly from NV12. No full-frame copy is needed. */
static void portrait_input_rotated(const uint8_t *frame, int8_t *input,
                                   const struct portrait_view *view, enum portrait_turn turn)
{
    const bool sideways = turn == portrait_cw || turn == portrait_ccw;
    const int col_extent = sideways ? view->height : view->width;
    const int row_extent = sideways ? view->width : view->height;
    const bool flip_col = turn != portrait_ccw, flip_row = turn != portrait_cw;
    int c0[FIT_WIDTH], c1[FIT_WIDTH], center[FIT_WIDTH];
    for (int x=0; x<FIT_WIDTH; ++x) {
        int q = flip_col ? FIT_WIDTH-1-x : x;
        c0[x]=(4*q+1)*col_extent/(4*FIT_WIDTH);
        c1[x]=(4*q+3)*col_extent/(4*FIT_WIDTH);
        center[x]=(2*q+1)*col_extent/(2*FIT_WIDTH);
    }
    memset(input,0,INPUT_BYTES);
    for (int y=0; y<FIT_HEIGHT; ++y) {
        int q = flip_row ? FIT_HEIGHT-1-y : y;
        int r0=(4*q+1)*row_extent/(4*FIT_HEIGHT);
        int r1=(4*q+3)*row_extent/(4*FIT_HEIGHT);
        int mid=(2*q+1)*row_extent/(2*FIT_HEIGHT);
        int8_t *dst=input+((y+TOP_PAD)*SEARCH_W+LEFT_PAD)*3;
        if (sideways) {
            const int x0=view->left+r0, x1=view->left+r1, xu=(view->left+mid)&~1;
            for (int x=0; x<FIT_WIDTH; ++x,dst+=3) {
                const uint8_t *a=frame+(view->top+c0[x])*AF_WIDTH;
                const uint8_t *b=frame+(view->top+c1[x])*AF_WIDTH;
                const uint8_t *uv=frame+(AF_HEIGHT+(view->top+center[x])/2)*AF_WIDTH+xu;
                write_pixel(dst,(a[x0]+a[x1]+b[x0]+b[x1]+2)>>2,uv);
            }
        } else {
            const uint8_t *a=frame+(view->top+r0)*AF_WIDTH, *b=frame+(view->top+r1)*AF_WIDTH;
            const uint8_t *uv=frame+(AF_HEIGHT+(view->top+mid)/2)*AF_WIDTH;
            for (int x=0; x<FIT_WIDTH; ++x,dst+=3) {
                int x0=view->left+c0[x], x1=view->left+c1[x], xu=(view->left+center[x])&~1;
                write_pixel(dst,(a[x0]+a[x1]+b[x0]+b[x1]+2)>>2,uv+xu);
            }
        }
    }
}
#endif

API void portrait_input(const uint8_t *frame, int8_t *input)
{
    portrait_input_view(frame, input, &default_view);
}

#if defined(PORTRAIT_CAMERA_LIBRARY) && defined(PORTRAIT_CENTER)
API void portrait_plan_frame(struct snapshot_plan *plan)
{
    for (int y=0;y<FIT_HEIGHT;++y) {
        int y0,y1,yu;
        input_rows(&default_view, y, &y0, &y1, &yu);
        snapshot_add_span(plan,y0,LEFT_SRC,LEFT_SRC+READ_WIDTH);
        snapshot_add_span(plan,y1,LEFT_SRC,LEFT_SRC+READ_WIDTH);
        snapshot_add_span(plan,yu,LEFT_SRC&~1,(LEFT_SRC+READ_WIDTH+1)&~1);
    }
}
#endif

#ifdef PORTRAIT_REGION_BENCH
/* Sample the face square directly from the current native NV12 frame. */
static void region_input(const uint8_t *frame, int8_t *input, const int32_t region[3])
{
    const int left = region[0], top = region[1], span = region[2];
    int x0[SEARCH_W], x1[SEARCH_W], xu[SEARCH_W];
    for (int x = 0; x < SEARCH_W; ++x) {
        const int center = left + (2 * x + 1) * span / (2 * SEARCH_W);
        xu[x] = (unsigned)center < AF_WIDTH ? center & ~1 : -1;
        x0[x] = eye_limit(left + (4 * x + 1) * span / (4 * SEARCH_W), 0, AF_WIDTH - 1);
        x1[x] = eye_limit(left + (4 * x + 3) * span / (4 * SEARCH_W), 0, AF_WIDTH - 1);
    }
    for (int y = 0; y < SEARCH_H; ++y) {
        int8_t *dst = input + y * SEARCH_W * 3;
        const int center = top + (2 * y + 1) * span / (2 * SEARCH_H);
        if ((unsigned)center >= AF_HEIGHT) {
            memset(dst, -14, SEARCH_W * 3);
            continue;
        }
        const int y0 = eye_limit(top + (4 * y + 1) * span / (4 * SEARCH_H), 0, AF_HEIGHT - 1);
        const int y1 = eye_limit(top + (4 * y + 3) * span / (4 * SEARCH_H), 0, AF_HEIGHT - 1);
        const uint8_t *a = frame + y0 * AF_WIDTH, *b = frame + y1 * AF_WIDTH;
        const uint8_t *uv = frame + (AF_HEIGHT + center / 2) * AF_WIDTH;
        for (int x = 0; x < SEARCH_W; ++x, dst += 3) {
            if (xu[x] < 0) {
                dst[0] = dst[1] = dst[2] = -14;
                continue;
            }
            const int luma = (a[x0[x]] + a[x1[x]] + b[x0[x]] + b[x1[x]] + 2) >> 2;
            write_pixel(dst, luma, uv + xu[x]);
        }
    }
}
#endif

static float clip(float x, float maximum)
{
    return x < 0 ? 0 : x > maximum ? maximum : x;
}

static float head_value(int index, int8_t code)
{
    return (code - head_scales[index].zero) * head_scales[index].step;
}

static float native_x(const struct portrait_view *view, float x)
{
    return view->left + (x - LEFT_PAD) * ((float)view->width / FIT_WIDTH);
}

static float native_y(const struct portrait_view *view, float y)
{
    return view->top + (y - TOP_PAD) * ((float)view->height / FIT_HEIGHT);
}

static void native_point(const struct portrait_view *view, enum portrait_turn turn,
                         float x, float y, float *sx, float *sy)
{
    const float u=(x-LEFT_PAD)/FIT_WIDTH, v=(y-TOP_PAD)/FIT_HEIGHT;
    switch (turn) {
    case portrait_cw:       *sx=view->left+v*view->width; *sy=view->top+(1-u)*view->height; return;
    case portrait_ccw:      *sx=view->left+(1-v)*view->width; *sy=view->top+u*view->height; return;
    case portrait_inverted: *sx=view->left+(1-u)*view->width; *sy=view->top+(1-v)*view->height; return;
    default:               *sx=native_x(view,x); *sy=native_y(view,y); return;
    }
}

static bool fits_view(const struct portrait_box *box, const struct portrait_view *view)
{
    const float w=box->right-box->x, h=box->bottom-box->y;
    if (w>.92f*view->width || h>.92f*view->height)
        return false;
    const float left=box->x>view->left ? box->x : view->left;
    const float top=box->y>view->top ? box->y : view->top;
    const float right=box->right<view->left+view->width ? box->right : view->left+view->width;
    const float bottom=box->bottom<view->top+view->height ? box->bottom : view->top+view->height;
    return right>left && bottom>top && (right-left)*(bottom-top)>=.70f*w*h;
}

static bool overlapping(struct portrait_box a, struct portrait_box b)
{
    const float w = (a.right < b.right ? a.right : b.right) - (a.x > b.x ? a.x : b.x);
    const float h = (a.bottom < b.bottom ? a.bottom : b.bottom) - (a.y > b.y ? a.y : b.y);
    return w > 0 && h > 0 && 1.3f * w * h >
           .3f * ((a.right - a.x) * (a.bottom - a.y) + (b.right - b.x) * (b.bottom - b.y));
}

static unsigned decode_view(struct portrait_search *work, const int8_t *out[12], const struct portrait_view *view,
                       uint32_t minimum, struct portrait_box faces[FACE_LIMIT],
                       float (*features)[6], enum portrait_turn turn, bool check_geometry)
{
    struct source_site { int level, index; } sites[CANDIDATES];
    const bool landmarks = out[9] != NULL;
    unsigned count = 0;
    for (int level = 0; level < 3; ++level) {
        const int stride = 8 << level, width = SEARCH_W / stride, height = SEARCH_H / stride;
        for (int k = 0; k < width * height; ++k) {
            const uint32_t confidence = (uint32_t)scores[level][out[level][k] + 128] *
                                        scores[3 + level][out[3 + level][k] + 128];
            if (confidence < minimum)
                continue;
            const int col = k % width, row = k / width;
            const int8_t *box = out[6 + level] + 4*k;
            const float x = (col + head_value(6 + level, box[0])) * stride;
            const float y = (row + head_value(6 + level, box[1])) * stride;
            float cx,cy;
            native_point(view,turn,x,y,&cx,&cy);
            if (cx < 0 || cx >= AF_WIDTH || cy < 0 || cy >= AF_HEIGHT)
                continue;
            const float rx = extents[level][box[2] + 128] * stride * .5f;
            const float ry = extents[level][box[3] + 128] * stride * .5f;
            float ax,ay,bx,by;
            native_point(view,turn,x-rx,y-ry,&ax,&ay);
            native_point(view,turn,x+rx,y+ry,&bx,&by);
            struct portrait_box result = {
                .x = clip(ax<bx?ax:bx,AF_WIDTH), .y = clip(ay<by?ay:by,AF_HEIGHT),
                .right = clip(ax>bx?ax:bx,AF_WIDTH), .bottom = clip(ay>by?ay:by,AF_HEIGHT),
                .score = confidence
            };
            if (result.right - result.x < 18 || result.bottom - result.y < 18)
                continue;
            if (check_geometry && !fits_view(&result,view))
                continue;
            if (landmarks) {
                const int8_t *points = out[9 + level] + 10*k;
                for (int side = 0; side < 2; ++side) {
                    result.eyes[2*side] = native_x(view, (col + head_value(9 + level, points[2*side])) * stride);
                    result.eyes[2*side+1] = native_y(view, (row + head_value(9 + level, points[2*side+1])) * stride);
                }
                if (result.eyes[0] > result.eyes[2]) {
                    float x0 = result.eyes[0], y0 = result.eyes[1];
                    result.eyes[0] = result.eyes[2]; result.eyes[1] = result.eyes[3];
                    result.eyes[2] = x0; result.eyes[3] = y0;
                }
            }
            if (features && landmarks)
                sites[count] = (struct source_site){level, k};
            work->candidates[count++] = result;
        }
    }
    unsigned kept = 0;
    while (kept < FACE_LIMIT) {
        uint32_t best = 0;
        unsigned slot = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (work->candidates[i].score > best) {
                best = work->candidates[i].score;
                slot = i;
            }
        }
        if (!best)
            break;
        struct portrait_box retained = work->candidates[slot];
        if (features && landmarks) {
            const struct source_site site = sites[slot];
            const int stride = 8 << site.level, width = SEARCH_W / stride;
            const int col = site.index % width, row = site.index / width;
            const int8_t *points = out[9 + site.level] + 10 * site.index;
            /* Preserve nose and both mouth corners from the same selected anchor. */
            for (int i = 0; i < 3; ++i) {
                features[kept][2*i] = native_x(view, (col + head_value(9 + site.level, points[4+2*i])) * stride);
                features[kept][2*i+1] = native_y(view, (row + head_value(9 + site.level, points[5+2*i])) * stride);
            }
        }
        faces[kept++] = retained;
        work->candidates[slot].score = 0;
        for (unsigned i = 0; i < count; ++i)
            if (work->candidates[i].score && overlapping(retained, work->candidates[i]))
                work->candidates[i].score = 0;
    }
    return kept;
}

static unsigned decode(struct portrait_search *work, const int8_t *out[12], uint32_t minimum,
                       struct portrait_box faces[FACE_LIMIT], float (*features)[6])
{
    return decode_view(work, out, &default_view, minimum, faces, features, portrait_upright, false);
}

static uint32_t head_hash(const int8_t *out[12])
{
    uint32_t hash = 2166136261u;
    const int channels[] = {1, 1, 4, 10};
    for (int k = 0; k < 12 && out[k]; ++k) {
        const int stride = 8 << (k % 3);
        const int bytes = (SEARCH_W / stride) * (SEARCH_H / stride) * channels[k / 3];
        for (int i = 0; i < bytes; ++i)
            hash = (hash ^ (uint8_t)out[k][i]) * 16777619u;
    }
    return hash;
}

#ifndef PORTRAIT_SCORE_LIMIT
#define PORTRAIT_SCORE_LIMIT UINT32_C(1546141041)
#endif

#ifdef PORTRAIT_FACE_RECALL
API unsigned portrait_search_view(struct portrait_search *work, const uint8_t *frame,
                                  const struct portrait_view *view, struct portrait_box faces[FACE_LIMIT])
{
    if (view->width <= 0 || view->height <= 0 || view->left < 0 || view->top < 0 ||
        view->left > AF_WIDTH-view->width || view->top > AF_HEIGHT-view->height)
        return 0;
    const int8_t *maps[12];
    portrait_input_view(frame, work->input, view);
    search_forward(work->input, work->arena, maps);
    return decode_view(work, maps, view, PORTRAIT_SCORE_LIMIT, faces, NULL, portrait_upright, false);
}

#include "roll-input.h"
API unsigned portrait_search_checked(struct portrait_search *work, const uint8_t *frame,
                                     const struct portrait_view *view, struct portrait_box faces[FACE_LIMIT],
                                     enum portrait_turn turn)
{
    if (view->width <= 0 || view->height <= 0 || view->left < 0 || view->top < 0 ||
        view->left > AF_WIDTH-view->width || view->top > AF_HEIGHT-view->height ||
        (unsigned)turn > portrait_ccw)
        return 0;
    const int8_t *maps[12];
    if (turn==portrait_upright)
        portrait_input_view(frame,work->input,view);
    else
        portrait_input_rotated(frame,work->input,view,turn);
    search_forward(work->input,work->arena,maps);
    return decode_view(work,maps,view,PORTRAIT_SCORE_LIMIT,faces,NULL,turn,true);
}
#endif

API unsigned portrait_once(struct portrait_search *work, const uint8_t *frame,
                           struct portrait_box faces[FACE_LIMIT], uint32_t *key)
{
    const int8_t *maps[12];
    portrait_input(frame, work->input);
    search_forward(work->input, work->arena, maps);
    const unsigned count = decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, NULL);
    *key = head_hash(maps);
    return count;
}

API unsigned portrait_once_features(struct portrait_search *work, const uint8_t *frame,
                                    struct portrait_box faces[FACE_LIMIT], float features[FACE_LIMIT][6])
{
    const int8_t *maps[12];
    portrait_input(frame, work->input);
    search_forward(work->input, work->arena, maps);
    return decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, features);
}

API unsigned portrait_patch_features(struct portrait_search *work, const int8_t *input,
                                     struct portrait_box faces[FACE_LIMIT], float features[FACE_LIMIT][6],
                                     uint32_t *key)
{
    const int8_t *maps[12];
    search_forward(input, work->arena, maps);
    const unsigned count = decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, features);
    *key = head_hash(maps);
    return count;
}

#ifdef PORTRAIT_REGION_BENCH
API unsigned portrait_region_features(struct portrait_search *work, const uint8_t *frame,
                                       const int32_t region[3], struct portrait_box faces[FACE_LIMIT],
                                       float features[FACE_LIMIT][6], uint32_t *key)
{
    region_input(frame, work->input, region);
    return portrait_patch_features(work, work->input, faces, features, key);
}
#endif

#ifdef PORTRAIT_CAMERA_LIBRARY
API void portrait_prepare_frame(struct portrait_search *work, const uint8_t *frame)
{
    portrait_input(frame, work->input);
}

API unsigned portrait_evaluate(struct portrait_search *work, struct portrait_box faces[FACE_LIMIT],
                               float features[FACE_LIMIT][6])
{
    const int8_t *maps[12];
    search_forward(work->input, work->arena, maps);
    return decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, features);
}

#ifdef PORTRAIT_REGION_BENCH
API void portrait_prepare_region(struct portrait_search *work, const uint8_t *frame, const int32_t region[3])
{
    region_input(frame, work->input, region);
}
#endif
#endif

#if !defined(_WIN32) && !defined(PORTRAIT_CAMERA_LIBRARY)
#include <inttypes.h>
#include <stdio.h>
#include <sys/reboot.h>
#include <time.h>

static uint64_t clock_ns(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (uint64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}

static int profile(void)
{
    FILE *file = fopen("/fixtures.bin", "rb");
    struct portrait_search *work = portrait_alloc();
#ifdef PORTRAIT_PATCH_BENCH
    const size_t unit = INPUT_BYTES;
#else
    const size_t unit = FRAME_BYTES;
#endif
    uint8_t *frame = malloc(unit);
    uint32_t count;
    if (!file || !work || !frame || fread(&count, sizeof(count), 1, file) != 1 || !count)
        return 1;
    printf("MEM %u %u %u %zu %zu\n", SEARCH_W, SEARCH_H, SEARCH_ARENA,
           sizeof(*work), sizeof(struct portrait_box));
    for (uint32_t i = 0; i < count; ++i) {
        if (fread(frame, 1, unit, file) != unit)
            return 2;
        const int8_t *maps[12];
        struct portrait_box faces[FACE_LIMIT];
#ifdef PORTRAIT_PATCH_BENCH
        float features[FACE_LIMIT][6];
        const uint64_t a = clock_ns(), b = a;
        search_forward((const int8_t *)frame, work->arena, maps);
        const uint64_t c = clock_ns();
        const unsigned n = decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, features);
#elif defined(PORTRAIT_REGION_BENCH)
        int32_t region[3];
        if (fread(region, sizeof(region), 1, file) != 1)
            return 2;
        float features[FACE_LIMIT][6];
        const uint64_t a = clock_ns();
        region_input(frame, work->input, region);
        const uint64_t b = clock_ns();
        search_forward(work->input, work->arena, maps);
        const uint64_t c = clock_ns();
        const unsigned n = decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, features);
#else
        if (i == 0)
            portrait_once(work, frame, faces, &(uint32_t){0});
        const uint64_t a = clock_ns();
        portrait_input(frame, work->input);
        const uint64_t b = clock_ns();
        search_forward(work->input, work->arena, maps);
        const uint64_t c = clock_ns();
        const unsigned n = decode(work, maps, PORTRAIT_SCORE_LIMIT, faces, NULL);
#endif
        const uint64_t d = clock_ns();
        printf("ROW %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %u %08x\n",
               i, b-a, c-b, d-c, n, head_hash(maps));
    }
    const int rest = fgetc(file);
    fclose(file);
    free(work);
    free(frame);
    return rest == EOF ? 0 : 3;
}

int main(void)
{
    printf("PORTRAIT_EXIT %d\n", profile());
    fflush(stdout);
    reboot(RB_POWER_OFF);
    return 0;
}
#endif
