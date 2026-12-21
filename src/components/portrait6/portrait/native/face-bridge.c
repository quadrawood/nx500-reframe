/* SPDX-License-Identifier: AGPL-3.0-only */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../model_box.h"
#include "face-bridge.h"
#include "../../yn_note.h"
#ifdef NXL_PORTRAIT_FACE_RECALL
#include "portrait-eyes.h"
#endif
#ifdef NXL_PORTRAIT_EYES
#include <time.h>
#endif
#ifdef NXL_PORTRAIT_RECALL_TIMING
#include <stdio.h>
#endif

enum { FRAME_WIDTH = 528, FRAME_HEIGHT = 352, FACE_CAPACITY = 10,
       NATIVE_CLUSTER_SUPPORT = 6, NATIVE_DETECTOR_SCORE = 11900 };

struct portrait_search;
extern struct portrait_search *portrait_alloc(void);
extern void portrait_prepare_frame(struct portrait_search *, const uint8_t *);
extern unsigned portrait_evaluate(struct portrait_search *, struct portrait_box *, float (*)[6]);
#ifdef NXL_PORTRAIT_FACE_RECALL
extern unsigned portrait_search_view(struct portrait_search *, const uint8_t *,
                                     const struct portrait_view *, struct portrait_box *);
extern unsigned portrait_search_checked(struct portrait_search *, const uint8_t *,
                                        const struct portrait_view *, struct portrait_box *, enum portrait_turn);
extern unsigned portrait_search_roll(struct portrait_search *, const uint8_t *,
                                    const struct portrait_roll *, struct portrait_box *, enum portrait_turn);
#endif

typedef int (*find_fn)(uint8_t *, int, int, int, int);
typedef int (*scan_fn)(void *, void *, void *, bool);
typedef void (*enroll_fn)(int, int, int, int, int, int);

struct native_box { int x, y, width, height; };
struct face_search_scope {
    const uint8_t *frame;
    struct native_box boxes[FACE_CAPACITY];
    unsigned box_count,local_calls;
    bool face_only, fresh, replace_scan, enrolled, searched, submitted;
#ifdef NXL_PORTRAIT_FACE_RECALL
    bool prepared;
#endif
};

/* This is the same native producer thread that owns the AF buffer. Scope is
 * cleared before publishing results, and only that thread can replace a scan. */
static _Thread_local struct face_search_scope scope;
/* Animal-only, limited to the OEM producer on this thread. Let the native
 * finder clear its per-frame state. No changes to enrollment or metering. */
static _Thread_local const uint8_t *animal_frame;
static _Thread_local unsigned animal_find;
void yn_animal_scope(const uint8_t *frame){
    animal_frame=frame;animal_find=0;
}
static _Thread_local struct portrait_search *model;
static find_fn original_find;
static scan_fn original_scan;
static enroll_fn enroll;
static bool (*local_scan)(uintptr_t);
static void prepare_face_frame(const uint8_t *frame);

void portrait_bind_search(find_fn find, scan_fn scan, enroll_fn register_face, bool (*tracking_call)(uintptr_t))
{
    original_find=find;
    original_scan=scan;
    enroll=register_face;
    local_scan=tracking_call;
}

#ifdef NXL_PORTRAIT_FACE_RECALL
enum recall_stage {
    FACE_CENTER, FACE_ZOOM, FACE_CONFIRM, FACE_REACQUIRE,
#ifdef NXL_PORTRAIT_FACE_HOLD
    FACE_FOLLOW64, FACE_FOLLOW96,
#endif
    FACE_STAGE_COUNT
};
static const uint64_t recall_limit_ns = 500000000ULL;
static _Thread_local struct {
    enum recall_stage next;
    struct eye_box proposal, anchor;
    uint64_t last_search, anchor_at;
    bool anchored;
} recall;
#ifdef NXL_PORTRAIT_FACE_HOLD
enum { FACE_FOLLOW_MISSES = 3, FACE_FOLLOW_OVERLAP = 45 };
static _Thread_local struct face_follow {
    struct eye_box face;
    uint64_t verified_at, observed_at;
    unsigned misses;
    enum recall_stage next;
} follow;

static bool follow_live(uint64_t now)
{
    return follow.verified_at && now >= follow.observed_at && now-follow.observed_at <= recall_limit_ns &&
           now-follow.verified_at <= EYE_SLOW_SAMPLE_NS + EYE_SLOW_GRACE_NS &&
           follow.misses < FACE_FOLLOW_MISSES;
}
#endif
#endif

#ifdef NXL_PORTRAIT_EYES
enum { LAST_TIME_BUCKET = 128 };
struct timing_histogram { unsigned count, bins[LAST_TIME_BUCKET+1]; };
struct timing_stats {
    struct timing_histogram wall, cpu;
    unsigned peak, over_30ms;
};
static _Thread_local struct timing_stats latency;

static uint64_t sample_clock(clockid_t clock)
{
    struct timespec now;
    if (clock_gettime(clock,&now)) return 0;
    return (uint64_t)now.tv_sec*1000000000u + (unsigned)now.tv_nsec;
}

static void record_time(struct timing_histogram *histogram, uint64_t elapsed)
{
    uint64_t ms = (elapsed + 999999u) / 1000000u;
    if (ms > LAST_TIME_BUCKET) ms = LAST_TIME_BUCKET;
    histogram->bins[ms]++;
    histogram->count++;
}

static unsigned percentile(const struct timing_histogram *histogram, unsigned p)
{
    if (!histogram->count) return 0;
    unsigned rank = (histogram->count/100)*p + ((histogram->count%100)*p + 99)/100;
    unsigned count = 0;
    for (unsigned i = 0; i < LAST_TIME_BUCKET; ++i) {
        count += histogram->bins[i];
        if (count >= rank) return i;
    }
    return LAST_TIME_BUCKET;
}

static void record_duration(struct timing_stats *stats, struct portrait_clock start, struct portrait_clock done)
{
    if (start.wall && done.wall >= start.wall) {
        uint64_t elapsed = done.wall - start.wall;
        record_time(&stats->wall, elapsed);
        if (elapsed/1000u > stats->peak) stats->peak = (unsigned)(elapsed/1000u);
        stats->over_30ms += elapsed > 30000000u;
    }
    if (start.cpu && done.cpu >= start.cpu) record_time(&stats->cpu, done.cpu-start.cpu);
}

static struct portrait_timing summarize(const struct timing_stats *stats)
{
    return (struct portrait_timing){stats->wall.count, percentile(&stats->wall,50),
        percentile(&stats->wall,95), stats->peak, stats->over_30ms,
        stats->cpu.count, percentile(&stats->cpu,95)};
}

struct portrait_timing nxl_portrait_timing(void)
{
    return summarize(&latency);
}

#ifdef NXL_PORTRAIT_RECALL_TIMING
enum { TIME_EYE64 = FACE_STAGE_COUNT, TIME_EYE32, TIME_CALLBACK, TIME_INTERVAL, TIME_COUNT };
static _Thread_local struct timing_stats path_times[TIME_COUNT];
static _Thread_local uint64_t last_callback;
static _Thread_local unsigned long_gaps;

struct portrait_clock nxl_portrait_clock(void)
{
    uint64_t wall = sample_clock(CLOCK_MONOTONIC);
    return (struct portrait_clock){wall, sample_clock(CLOCK_THREAD_CPUTIME_ID)};
}

void nxl_portrait_eye_elapsed(struct portrait_clock start, uint64_t wall_done, bool refined)
{
    struct portrait_clock done = {wall_done, sample_clock(CLOCK_THREAD_CPUTIME_ID)};
    record_duration(&path_times[refined ? TIME_EYE64 : TIME_EYE32], start, done);
}

struct portrait_clock nxl_portrait_callback_begin(bool active)
{
    if (!active) {
        last_callback = 0;
        return (struct portrait_clock){0};
    }
    struct portrait_clock start = nxl_portrait_clock();
    if (last_callback && start.wall > last_callback) {
        if (start.wall-last_callback <= recall_limit_ns) {
            const struct portrait_clock previous = {last_callback, 0};
            record_duration(&path_times[TIME_INTERVAL], previous, start);
        } else {
            long_gaps++;
        }
    }
    last_callback = start.wall;
    return start;
}

void nxl_portrait_callback_elapsed(struct portrait_clock start)
{
    if (!start.wall) return;
    uint64_t cpu_done = sample_clock(CLOCK_THREAD_CPUTIME_ID);
    const struct portrait_clock done = {sample_clock(CLOCK_MONOTONIC), cpu_done};
    record_duration(&path_times[TIME_CALLBACK], start, done);
}

int nxl_portrait_format_timing(char *out, unsigned capacity)
{
    static const char *const paths[TIME_COUNT] = {
        [FACE_CENTER] = "center", [FACE_ZOOM] = "zoom", [FACE_CONFIRM] = "confirm",
        [FACE_REACQUIRE] = "reacquire",
#ifdef NXL_PORTRAIT_FACE_HOLD
        [FACE_FOLLOW64] = "follow64", [FACE_FOLLOW96] = "follow96",
#endif
        [TIME_EYE64] = "eye64", [TIME_EYE32] = "eye32",
        [TIME_CALLBACK] = "callback", [TIME_INTERVAL] = "interval"
    };
    int used = snprintf(out, capacity, " timing=1 timing_gaps=%u", long_gaps);
    if (used < 0 || (unsigned)used >= capacity) return -1;
    for (unsigned i = 0; i < TIME_COUNT; ++i) {
        const struct portrait_timing s = summarize(&path_times[i]);
        /* n, wall P95 ms, peak wall us, over 30 ms, CPU n, CPU P95 ms. */
        int size = snprintf(out+used, capacity-used, " t_%s=%u,%u,%u,%u,%u,%u", paths[i],
            s.samples, s.wall_p95_ms, s.wall_peak_us, s.over_30ms, s.cpu_samples, s.cpu_p95_ms);
        if (size < 0 || (unsigned)size >= capacity-(unsigned)used) return -1;
        used += size;
    }
    return used;
}
#endif
#endif

#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
static _Thread_local struct {
    uint64_t start,cpu,ready,wall0,cpu0;
    unsigned path,turn,raw,score,us,cpu_us,fast;
    struct portrait_view view;
} pr;
static _Thread_local uint64_t probe_retry;
static unsigned micros(uint64_t a,uint64_t b){
    return a && b>=a ? (unsigned)((b-a)/1000) : 0;
}
static void start_search(unsigned path,struct portrait_view view,unsigned turn,bool fast){
    if(!pr.start)return;
    pr.path=path;pr.view=view;pr.turn=turn;pr.fast=fast;
    pr.cpu0=sample_clock(CLOCK_THREAD_CPUTIME_ID);
    pr.wall0=sample_clock(CLOCK_MONOTONIC);
}
static void stop_search(unsigned n,const struct portrait_box *boxes){
    if(!pr.start)return;
    pr.us=micros(pr.wall0,sample_clock(CLOCK_MONOTONIC));
    pr.cpu_us=micros(pr.cpu0,sample_clock(CLOCK_THREAD_CPUTIME_ID));
    pr.raw=n;
    if(n)pr.score=boxes[0].score;
}
static void probe_end(void);
void nxl_portrait_begin(const uint8_t *frame, bool face_only)
{
    scope.local_calls=0;
    scope.frame = frame;
    scope.face_only = face_only;
    scope.searched = false;
    scope.submitted = false;
    scope.box_count = 0;
#ifdef NXL_PORTRAIT_FACE_RECALL
    scope.prepared = false;
#endif
    pr.start=0;
    if (face_only) {
        uint64_t t=sample_clock(CLOCK_MONOTONIC);
        if(t && t>=probe_retry){
            pr=(__typeof__(pr)){.start=t,.cpu=sample_clock(CLOCK_THREAD_CPUTIME_ID)};
        }
        prepare_face_frame(frame);
        if(pr.start)pr.ready=sample_clock(CLOCK_MONOTONIC);
    }
}

void nxl_portrait_end(void)
{
    if(pr.start)probe_end();
    scope.frame = NULL;
}

unsigned yn_local_calls(void){return scope.local_calls;}
bool nxl_portrait_searched(void)
{
    return scope.searched;
}

static void store_boxes(const struct portrait_box *candidates, unsigned count)
{
    scope.box_count = 0;
    for (unsigned i = 0; i < count && i < FACE_CAPACITY; ++i) {
        const struct portrait_box *box = &candidates[i];
        if (!(box->x >= 0 && box->y >= 0 && box->right <= FRAME_WIDTH &&
              box->bottom <= FRAME_HEIGHT && box->right - box->x >= 18 &&
              box->bottom - box->y >= 18))
            continue;
        const int x = (int)(box->x + 0.5f), y = (int)(box->y + 0.5f);
        const int right = (int)(box->right + 0.5f), bottom = (int)(box->bottom + 0.5f);
        scope.boxes[scope.box_count++] = (struct native_box){x, y, right - x, bottom - y};
    }
}

static void prepare_boxes(const uint8_t *frame)
{
    struct portrait_box candidates[FACE_CAPACITY];
    portrait_prepare_frame(model, frame);
    store_boxes(candidates, portrait_evaluate(model, candidates, NULL));
}

#ifdef NXL_PORTRAIT_FACE_RECALL
static bool face_eye_size(int width, int height)
{
    return width >= 32 && height >= 32 && width <= 160 && height <= 160;
}

void nxl_portrait_clear_recovery(void)
{
    recall.next = FACE_CENTER;
    recall.last_search = 0;
#ifdef NXL_PORTRAIT_FACE_HOLD
    follow = (struct face_follow){0};
#endif
}

void nxl_portrait_request_recovery(const struct eye_box *face, uint64_t now)
{
#ifdef NXL_PORTRAIT_FACE_HOLD
    /* A cached eye must not re-arm recovery after the local retry limit. */
    if (follow.verified_at) return;
#endif
    if (!now || !face_eye_size(face->w, face->h) || !eye_box_in_frame(*face, FRAME_WIDTH, FRAME_HEIGHT))
        return;
    recall.anchor = *face;
    recall.next = FACE_REACQUIRE;
    recall.last_search = recall.anchor_at = now;
}

static struct portrait_view recovery_view(struct eye_box face)
{
    /* Keep a small face large enough for the model and leave room for motion. */
    int scaled_width = face.w*4/3;
    int half_height = eye_limit(scaled_width > face.h ? scaled_width : face.h, 64, 140);
    int width = 3*half_height, height = 2*half_height;
    return (struct portrait_view){
        eye_limit(face.x+(face.w-width)/2, 0, FRAME_WIDTH-width),
        eye_limit(face.y+(face.h-height)/2, 0, FRAME_HEIGHT-height), width, height};
}

static unsigned face_overlap(struct eye_box a, struct eye_box b)
{
    int left = a.x > b.x ? a.x : b.x, top = a.y > b.y ? a.y : b.y;
    int right = a.x+a.w < b.x+b.w ? a.x+a.w : b.x+b.w;
    int bottom = a.y+a.h < b.y+b.h ? a.y+a.h : b.y+b.h;
    if (left >= right || top >= bottom) return 0;
    int area = (right-left)*(bottom-top);
    return 100u*area / (a.w*a.h+b.w*b.h-area);
}

static bool matching_face(const struct eye_box *anchor, unsigned minimum, struct eye_box *matched, bool for_eyes)
{
    unsigned best = 0;
    for (unsigned i = 0; i < scope.box_count; ++i) {
        const struct native_box box = scope.boxes[i];
        if (for_eyes && !face_eye_size(box.width, box.height))
            continue;
        const struct eye_box candidate = {box.x, box.y, box.width, box.height};
        const unsigned match = anchor ? face_overlap(candidate, *anchor) : 100;
        if (match >= minimum && match > best) {
            best = match;
            *matched = candidate;
        }
    }
    return best != 0;
}

static void enroll_one_face(struct eye_box face)
{
    scope.boxes[0] = (struct native_box){face.x, face.y, face.w, face.h};
    scope.box_count = 1;
}

static struct portrait_view recovery_view(struct eye_box face);
#include "face-stability.h"
static void probe_end(void){
    const uint64_t done=sample_clock(CLOCK_MONOTONIC);
    const unsigned cpu=micros(pr.cpu,sample_clock(CLOCK_THREAD_CPUTIME_ID));
    static _Thread_local unsigned rows;
    if(rows>=12000){probe_retry=UINT64_MAX;return;}
    int fd=open("/tmp/yn164.csv",O_WRONLY|O_APPEND|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0){probe_retry=done+1000000000ULL;return;}
    ++rows;
    struct native_box b=scope.box_count?scope.boxes[0]:(struct native_box){0};
    char line[384];
    int n=snprintf(line,sizeof line,"%llu,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%d,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%u,%u\n",
      (unsigned long long)(pr.start/1000),micros(pr.start,pr.ready),micros(pr.start,done),cpu,
      pr.path,pr.fast,pr.us,pr.cpu_us,pr.turn,pr.view.left,pr.view.top,pr.view.width,pr.view.height,
      pr.raw,pr.score,(unsigned)scope.fresh,scope.box_count,(unsigned)face_filter.roll.active,
      face_filter.roll.angle,b.x,b.y,b.width,b.height,micros(done,face_filter.next_search),micros(pr.start,pr.wall0));
    if(n<=0 || (unsigned)n>=sizeof line || write(fd,line,(size_t)n)!=n)probe_retry=done+1000000000ULL;
    close(fd);
}

int nxl_face_bridge_used(void) { return face_filter.bridging; }

int nxl_portrait_face_boxes(struct eye_box *boxes)
{
    if (!scope.face_only)
        return -1;
    for (unsigned i = 0; i < scope.box_count; ++i)
        boxes[i] = as_eye_box(scope.boxes[i]);
    return (int)scope.box_count;
}

void nxl_portrait_reset_face_filter(void)
{
    clear_face_filter();
    face_filter.last_search_end = face_filter.last_search_cost = face_filter.last_advance = 0;
    face_filter.peeked_deadline = 0;
    face_filter.fast_used = 0;
    face_filter.cooldown_until = 0;
}

#ifdef NXL_PORTRAIT_FACE_HOLD
void nxl_portrait_keep_face(const struct eye_box *face, uint64_t now, bool measured)
{
    recall.next = FACE_CENTER;
    recall.last_search = 0;
    if (!now || !face_eye_size(face->w, face->h) || !eye_box_in_frame(*face, FRAME_WIDTH, FRAME_HEIGHT)) return;

    const bool same = follow_live(now) && face_overlap(follow.face, *face) >= FACE_FOLLOW_OVERLAP;
    if (measured) {
        const enum recall_stage next = same ? follow.next : FACE_FOLLOW64;
        follow = (struct face_follow){.face=*face, .verified_at=now, .observed_at=now, .next=next};
    } else if (same) {
        /* A stock track can move the crop, but only a new model result renews it. */
        follow.face = *face;
        follow.observed_at = now;
    }
}

static void prepare_follow(const uint8_t *frame, uint64_t now, enum recall_stage stage)
{
    struct eye_box candidate;
    bool found;
    if (stage == FACE_FOLLOW64) {
        found = portrait_confirm_face(frame, follow.face, &candidate) && face_eye_size(candidate.w, candidate.h) &&
                face_overlap(candidate, follow.face) >= FACE_FOLLOW_OVERLAP;
    } else {
        const struct portrait_view view = recovery_view(follow.face);
        struct portrait_box candidates[FACE_CAPACITY];
        store_boxes(candidates, portrait_search_view(model, frame, &view, candidates));
        found = matching_face(&follow.face, FACE_FOLLOW_OVERLAP, &candidate, true);
    }
    scope.box_count = 0;
    if (found) {
        enroll_one_face(candidate);
        follow = (struct face_follow){.face=candidate, .verified_at=now, .observed_at=now, .next=stage};
    } else {
        follow.misses++;
        follow.next = stage == FACE_FOLLOW64 ? FACE_FOLLOW96 : FACE_FOLLOW64;
    }
}
#endif

static enum recall_stage recall_stage_at(uint64_t now)
{
#ifdef NXL_PORTRAIT_FACE_HOLD
    if (follow_live(now)) return follow.next;
#endif
    /* Expire both unfinished searches and unconfirmed boxes across viewfinder gaps. */
    if (!now || now < recall.last_search || now-recall.last_search > recall_limit_ns ||
        (recall.next == FACE_CONFIRM && recall.anchored && now-recall.anchor_at > recall_limit_ns))
        return FACE_CENTER;
    return recall.next;
}

static void prepare_with_recall(const uint8_t *frame, uint64_t now, enum recall_stage stage)
{
    recall.last_search = now;
    recall.next = FACE_CENTER;

#ifdef NXL_PORTRAIT_FACE_HOLD
    if (stage == FACE_FOLLOW64 || stage == FACE_FOLLOW96) {
        prepare_follow(frame, now, stage);
        return;
    }
#endif
    if (stage == FACE_CENTER) {
        prepare_boxes(frame);
        if (now && !scope.box_count)
            recall.next = FACE_ZOOM;
        return;
    }

    if (stage == FACE_CONFIRM) {
        struct eye_box confirmed;
        scope.box_count = 0;
        if (portrait_confirm_face(frame, recall.proposal, &confirmed) && face_eye_size(confirmed.w, confirmed.h) &&
            (!recall.anchored || face_overlap(confirmed, recall.anchor) >= 25))
            enroll_one_face(confirmed);
        return;
    }

    const struct portrait_view lower = {(FRAME_WIDTH-270)/2, PORTRAIT_CENTER_Y+PORTRAIT_CENTER_H-180, 270, 180};
    recall.anchored = stage == FACE_REACQUIRE;
    const struct portrait_view view = recall.anchored ? recovery_view(recall.anchor) : lower;
    struct portrait_box candidates[FACE_CAPACITY];
    store_boxes(candidates, portrait_search_view(model, frame, &view, candidates));
    if (matching_face(recall.anchored ? &recall.anchor : NULL, 25, &recall.proposal, true))
        recall.next = FACE_CONFIRM;
    scope.box_count = 0;
}
#endif

int portrait_find(uint8_t *image, int width, int height, int xscale, int yscale);

int portrait_find(uint8_t *image, int width, int height, int xscale, int yscale)
{
    if (!original_find)
        return 0;
    if (animal_frame && image==animal_frame && width==FRAME_WIDTH &&
        height==FRAME_HEIGHT && xscale==100 && yscale==100) {
        ++animal_find;
        int result=original_find(image,width,height,xscale,yscale);
        --animal_find;
        return result;
    }
    if (scope.frame)
        scope.searched = true;
    if (!scope.frame || image != scope.frame || width != FRAME_WIDTH || height != FRAME_HEIGHT ||
        xscale != 100 || yscale != 100 || scope.replace_scan)
        return original_find(image, width, height, xscale, yscale);

    if (!model && enroll)
        model = portrait_alloc();
    if (!enroll || !model) {
        scope.face_only = false;
        return original_find(image, width, height, xscale, yscale);
    }

#ifdef NXL_PORTRAIT_EYES
    uint64_t wall = sample_clock(CLOCK_MONOTONIC);
    uint64_t cpu = sample_clock(CLOCK_THREAD_CPUTIME_ID);
#endif
#ifdef NXL_PORTRAIT_FACE_RECALL
    const bool first = !scope.prepared;
    enum recall_stage stage = FACE_CENTER;
    if (first) {
        stage = recall_stage_at(wall);
        prepare_with_recall(image, wall, stage);
        scope.fresh = scope.box_count != 0;
        scope.prepared = true;
    }
#else
    prepare_boxes(image);
#endif
    scope.replace_scan = true;
    scope.enrolled = false;
    int result = original_find(image, width, height, xscale, yscale);
    scope.replace_scan = false;
#ifdef NXL_PORTRAIT_EYES
    uint64_t cpu_done = sample_clock(CLOCK_THREAD_CPUTIME_ID);
    const struct portrait_clock start = {wall, cpu};
    const struct portrait_clock done = {sample_clock(CLOCK_MONOTONIC), cpu_done};
    record_duration(&latency, start, done);
#ifdef NXL_PORTRAIT_RECALL_TIMING
    if (first) record_duration(&path_times[stage], start, done);
#endif
#endif
    return result;
}

int portrait_scan(void *pyramid, void *detector, void *region, bool full);

__attribute__((noinline)) int portrait_scan(void *pyramid, void *detector, void *region, bool full)
{
    if(animal_frame){
        if(animal_find){++yn_note.skip_full;return 0;}
        if(region && !full && local_scan && local_scan((uintptr_t)__builtin_return_address(0))){
            ++yn_note.skip_local;return 0;
        }
    }
    if (!scope.replace_scan) {
        if (scope.frame && scope.face_only) {
            uintptr_t caller = (uintptr_t)__builtin_return_address(0);
            if (!scope.box_count || !region || full || !local_scan(caller))
                return 0;
        }
        if(scope.frame && region && !full && local_scan((uintptr_t)__builtin_return_address(0)))scope.local_calls++;
        return original_scan ? original_scan(pyramid, detector, region, full) : 0;
    }
    if (scope.enrolled)
        return 0;
    scope.enrolled = true;
    scope.submitted |= scope.fresh && scope.box_count != 0;
    /* YuNet applies its own confidence threshold and NMS. The original cluster
     * filter counts overlapping native detections and requires six supports. */
    for (unsigned i = 0; i < scope.box_count; ++i) {
        const struct native_box *box = &scope.boxes[i];
        for (int j = 0; j < NATIVE_CLUSTER_SUPPORT; ++j)
            enroll(0, box->x, box->y, box->width, box->height, NATIVE_DETECTOR_SCORE);
    }
    return scope.box_count * NATIVE_CLUSTER_SUPPORT;
}

bool nxl_portrait_submitted(void)
{
    return scope.submitted;
}
