/* SPDX-License-Identifier: AGPL-3.0-only */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "eye_policy.h"
#include "../../focus_mode.h"
#include "../../yn_note.h"
#if defined(NXL_EYE_YUNET)
#include "eye_yunet.h"
#ifdef NXL_PORTRAIT_EYES
#include "face-bridge.h"
#include "portrait-eyes.h"
#ifdef NXL_PORTRAIT_EYE_GAP
#include "portrait-gap.h"
#endif
#define EYE_BACKEND " model=yunet64-int8-v1"
#else
#define EYE_BACKEND " model=yunet32-int8-v1"
#endif
#elif defined(NXL_EYE_MNP)
#include "eye_mnp.h"
#define EYE_BACKEND " model=mnp-s8-v1"
#else
#define EYE_BACKEND ""
#endif

/* Layout verified against NX500 1.12 capture-fw and libface. */
enum {
    FD_FACE_STRIDE = 0x14,
    FD_SLOT_VALID = 0x10,
    FD_FACE_LIMIT = 10,
    FD_ANGLE = 0x258,
    FD_RESULT_PTR = 0x78,
    FD_RESULT_BYTES = 0x444,
    FD_HISTORY = 0x7c,
    FD_TRACK_COUNT = 0x454,
    FD_METER_Y = 0x488,
    FD_SHARED_BYTES = 0x494,
    FD_MAIN = 0x398,
    FD_COUNT = 0x39c,
    FD_VALID = 0x3a0,
    FD_SELF_SHOT = 0x44a,
    FD_SMILE = 0x44b,
    FD_WINK = 0x44c,
    FD_FRAME = 0x45c,
    FD_WIDTH = 528,
    FD_HEIGHT = 352,
    UI_FACE_DETECTION = 0x1fb,
    UI_CAPTURE_AF = 0xe3,
    UI_FACE_NORMAL = 1,
    UI_AF_MANUAL = 3
};

typedef int (*face_fn)(void *, unsigned char *, int, int, int, int);
typedef int (*eye_fn)(const unsigned char *, int, int, void *);
typedef int (*ui_get_fn)(int);

bool portrait_enabled(void);
bool portrait_eye_enabled(void);
int portrait_mode(void);
int bird_frame(const uint8_t *,struct eye_box *,int,int,struct eye_box *);
void bird_invalidate(void);
void nxl_sample_direction(int);
extern _Thread_local int nxl_movie;
int nxl_face_bridge_used(void);
bool nxl_portrait_submitted(void);
void portrait_progress(const char *);
static face_fn stock_face;
#ifndef NXL_EYE_YUNET
static eye_fn stock_eye;
#endif
static ui_get_fn ui_get;
static struct eye_track track;
static struct face_motion motion;
static void *track_owner;
static struct {
    unsigned char *result;
    uint32_t next_frame;
    size_t face_offset;
    struct eye_box original;
    struct eye_box published;
#ifdef NXL_PORTRAIT_EYE_GAP
    bool from_gap;
#endif
} pending;
#ifdef NXL_PORTRAIT_EYE_GAP
typedef int (*face_meter_fn)(void *, unsigned char *, int, int, unsigned char *);
typedef void (*face_select_fn)(void *, int, int, unsigned char *);
static face_meter_fn meter_luma, meter_chroma;
static face_select_fn select_main_face;
/* Read-only SD probe reads this data symbol. No camera-thread I/O. */
__attribute__((visibility("hidden"), used))
volatile uint32_t portrait_face_trace[TRACE_LENGTH] = {[TRACE_MAGIC]=0x46443136};
static struct portrait_gap eye_gap;
static struct {
    struct eye_box primary;
    unsigned main, count, meter[3];
    unsigned char valid;
} raw_gap_result;
static unsigned eye_gap_attempts, eye_gap_holds;
#endif
static unsigned detect_calls, eye_frames, peak_us, single_face_frames, eye_timeouts;
#ifndef NXL_PORTRAIT_RELEASE
static unsigned native_hits;
#endif
static unsigned probe_misses, early_tries, early_hits, face_gaps, extended_hold_frames;
enum loss_reason { FIRST, GEOMETRY, VALID_FLAG, NO_FACE, MULTIPLE, GATE, BOUNDS, RESET, EXPIRED, NO_EYE, LOSS_COUNT };
static enum loss_reason last_loss;
static unsigned wait_frames[LOSS_COUNT], jumps, invalid_flags, motion_frames;
static unsigned return_tries, return_hits, move_tries, move_hits, cooldown_frames;
static unsigned face_returns, gate_releases;
static bool previous_eye;
static unsigned private_frames, discarded_publications;
#ifdef NXL_PORTRAIT_EYES
static struct portrait_side portrait_eye = {.selected=-1,.pending=-1};
static bool portrait_was_single;
static unsigned eye64_calls, eye64_deferrals, same_face_holds, short_face_returns;
#ifdef NXL_PORTRAIT_STABILIZE
static struct portrait_box_filter eye_box_filter;
#endif
#endif
#ifdef NXL_EYE_YUNET
static unsigned both_points, left_measurements, right_measurements, no_face_frames;
static unsigned multi_face_frames, multi_eye_frames, main_changes, reduced_entries, reduced_exits;
static unsigned roi_jitter_frames;
static struct {
    struct eye_box face, target;
    unsigned side, faces;
    int main_face;
} last_publication = {.main_face = -1};
#endif

/* FaceDetection on firmware 1.12 only uses the result pointer and the face
 * history of this owner. The original FThread, mailbox and public pointer
 * remain at their real addresses throughout the callback. */
struct fd_work_owner {
    unsigned char unused_thread_fields[FD_RESULT_PTR];
    unsigned char *result;
    unsigned char history[FD_RESULT_BYTES];
};
_Static_assert(offsetof(struct fd_work_owner, history) == FD_HISTORY, "FD owner history ABI");
_Static_assert(sizeof(struct fd_work_owner) == 0x4c0, "FD owner size");
static uint64_t next_report;
/* Two additional eye measurements in any rolling second, across all owners. */
static uint64_t older_early, latest_early;
static struct {
    void *owner;
    uint64_t last_face_at;
    unsigned zeros;
} gap;
static unsigned gap_returns, gap_first_hits, one_zero_returns, longest_zero_run, longest_return_ms;
static unsigned gap_probes, gap_hits, gap_budget_waits, gap_spacing_waits;
enum previous_box { NO_PREVIOUS_BOX, FACE_RESTORED, STOCK_REPLACED_BOX, EYE_WITH_OTHER_FRAME, HISTORY_COUNT };
static unsigned gap_history[HISTORY_COUNT];

static void observe_zero_result(void *owner)
{
    if (track.valid) {
        gap.owner = owner;
        gap.last_face_at = track.last_frame;
        gap.zeros = 1;
    } else if (gap.owner == owner && gap.zeros < UINT32_MAX) {
        gap.zeros++;
    }
}

static bool finish_zero_run(void *owner, uint64_t now)
{
    bool returned = gap.owner == owner && gap.zeros != 0 && now >= gap.last_face_at;
    if (returned) {
        uint64_t ms = (now - gap.last_face_at) / 1000000;
        gap_returns++;
        one_zero_returns += gap.zeros == 1;
        if (gap.zeros > longest_zero_run) longest_zero_run = gap.zeros;
        if (ms > longest_return_ms) longest_return_ms = ms > UINT32_MAX ? UINT32_MAX : (unsigned)ms;
    }
    gap.owner = NULL;
    gap.zeros = 0;
    return returned;
}

static void end_eye_run(bool eligible)
{
#ifdef NXL_EYE_YUNET
    track.published_eye = false;
#endif
    if (previous_eye) {
        if (eligible) face_returns++;
        else gate_releases++;
        previous_eye = false;
    }
}

static void lose_eye(enum loss_reason reason, bool allow_retry)
{
    if (track.valid) {
        jumps += reason == GEOMETRY;
        invalid_flags += reason == VALID_FLAG;
        face_gaps += reason == NO_FACE && allow_retry;
    }
    track.retry_pending = allow_retry && (track.valid || track.retry_pending);
    track.valid = false;
    track.candidate_valid = false;
#ifdef NXL_PORTRAIT_EYES
    if (!allow_retry) {
        portrait_side_reset(&portrait_eye);
        portrait_was_single = false;
    }
#endif
#ifdef NXL_EYE_YUNET
    track.published_eye = false;
#endif
    if (reason != GEOMETRY)
        motion.previous_at = motion.latest_at = 0;
    last_loss = reason;
}

static uint64_t clock_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * 1000000000 + (unsigned)now.tv_nsec;
}

static unsigned read_value(const unsigned char *result, unsigned offset)
{
    unsigned value;
    memcpy(&value, result + offset, sizeof(value));
    return value;
}

static bool valid_main_face(unsigned faces, unsigned main_face)
{
#ifdef NXL_EYE_YUNET
    return faces <= FD_FACE_LIMIT && main_face < faces;
#else
    return faces == 1 && main_face == 0;
#endif
}

static unsigned char *face_result(const void *instance)
{
    unsigned char *result = NULL;
    if (instance != NULL)
        memcpy(&result, (const unsigned char *)instance + FD_RESULT_PTR, sizeof(result));
    return result;
}

static void report(const char *state, uint64_t now)
{
#ifdef NXL_PORTRAIT_RELEASE
    portrait_progress(state);
#else
#ifdef NXL_PORTRAIT_EYES
#ifdef NXL_PORTRAIT_RECALL_TIMING
    char line[3200], timing[900];
    if (nxl_portrait_format_timing(timing, sizeof(timing)) < 0)
        return;
#else
    char line[2200];
#endif
    struct portrait_timing search = nxl_portrait_timing();
#else
    char line[1664];
#endif
    int length = snprintf(line, sizeof(line),
        "NXL_EYE_AF2 pid=%ld state=%s native=%u extra=%u eye_frames=%u peak_us=%u reduced=%u single_face_frames=%u eye_timeouts=%u"
        " probe_misses=%u early_tries=%u early_hits=%u face_gaps=%u extended_hold_frames=%u"
        " jumps=%u invalid_flags=%u motion_frames=%u return_tries=%u return_hits=%u move_tries=%u move_hits=%u cooldown_frames=%u"
        " wait_first=%u wait_geom=%u wait_valid=%u wait_no_face=%u wait_multi=%u wait_gate=%u wait_bounds=%u"
        " wait_reset=%u wait_expired=%u face_returns=%u gate_releases=%u wait_no_eye=%u"
        " gap_returns=%u gap_first_hits=%u one_zero_returns=%u longest_zero_run=%u longest_return_ms=%u"
        " gap_probes=%u gap_hits=%u gap_budget_waits=%u prior_unknown=%u prior_face=%u prior_changed=%u"
        " prior_eye_seq=%u gap_spacing_waits=%u private_frames=%u discarded_publications=%u"
#ifdef NXL_EYE_YUNET
        " both_points=%u left_measured=%u right_measured=%u no_face_frames=%u"
        " multi_face_frames=%u multi_eye_frames=%u main_changes=%u reduced_entries=%u reduced_exits=%u"
        " roi_jitter_frames=%u"
#ifdef NXL_PORTRAIT_EYES
        " eye64_calls=%u eye64_deferrals=%u same_face_holds=%u short_face_returns=%u"
        " fdscan_samples=%u fdscan_wall_p50_ms=%u fdscan_wall_p95_ms=%u fdscan_wall_peak_us=%u fdscan_over_30ms=%u"
        " fdscan_cpu_samples=%u fdscan_cpu_p95_ms=%u"
#endif
#ifdef NXL_PORTRAIT_EYE_GAP
        " eye_gap_attempts=%u eye_gap_holds=%u"
#endif
#ifdef NXL_PORTRAIT_RECALL_TIMING
        "%s"
#endif
        " focus=stable2"
        " faces=%u main_face=%d"
        " side=%u face=%d,%d,%d,%d target=%d,%d,%d,%d policy=primary-v2"
#endif
        EYE_BACKEND " schema=28\n",
        (long)getpid(), state, native_hits, detect_calls, eye_frames, peak_us, (unsigned)track.reduced_rate,
        single_face_frames, eye_timeouts, probe_misses, early_tries, early_hits, face_gaps, extended_hold_frames,
        jumps, invalid_flags, motion_frames, return_tries, return_hits, move_tries, move_hits, cooldown_frames,
        wait_frames[FIRST], wait_frames[GEOMETRY], wait_frames[VALID_FLAG], wait_frames[NO_FACE],
        wait_frames[MULTIPLE], wait_frames[GATE], wait_frames[BOUNDS], wait_frames[RESET],
        wait_frames[EXPIRED], face_returns, gate_releases, wait_frames[NO_EYE],
        gap_returns, gap_first_hits, one_zero_returns, longest_zero_run, longest_return_ms,
        gap_probes, gap_hits, gap_budget_waits, gap_history[NO_PREVIOUS_BOX], gap_history[FACE_RESTORED],
        gap_history[STOCK_REPLACED_BOX], gap_history[EYE_WITH_OTHER_FRAME], gap_spacing_waits, private_frames, discarded_publications
#ifdef NXL_EYE_YUNET
        , both_points, left_measurements, right_measurements, no_face_frames,
        multi_face_frames, multi_eye_frames, main_changes, reduced_entries, reduced_exits,
        roi_jitter_frames,
#ifdef NXL_PORTRAIT_EYES
        eye64_calls, eye64_deferrals, same_face_holds, short_face_returns,
        search.samples, search.wall_p50_ms, search.wall_p95_ms, search.wall_peak_us, search.over_30ms,
        search.cpu_samples, search.cpu_p95_ms,
#endif
#ifdef NXL_PORTRAIT_EYE_GAP
        eye_gap_attempts, eye_gap_holds,
#endif
#ifdef NXL_PORTRAIT_RECALL_TIMING
        timing,
#endif
        last_publication.faces, last_publication.main_face, last_publication.side,
        last_publication.face.x, last_publication.face.y, last_publication.face.w, last_publication.face.h,
        last_publication.target.x, last_publication.target.y, last_publication.target.w, last_publication.target.h
#endif
        );
    if (length <= 0 || (unsigned)length >= sizeof(line))
        return;
    int fd = open("/tmp/nx-lut-lite/eye-af.status", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd >= 0) {
        (void)write(fd, line, (size_t)length);
        (void)close(fd);
    }
#endif
    next_report = now + 5000000000ULL;
}

void portrait_bind_model(face_fn face, ui_get_fn get, face_meter_fn luma, face_meter_fn chroma,
                         face_select_fn select)
{
    stock_face=face;
    ui_get=get;
    meter_luma=luma;
    meter_chroma=chroma;
    select_main_face=select;
}

static bool normal_face_af(void)
{
    if (!portrait_enabled() || !ui_get || ui_get(UI_FACE_DETECTION) != UI_FACE_NORMAL)
        return false;
    int af_mode = ui_get(UI_CAPTURE_AF);
    return af_mode >= 0 && af_mode < UI_AF_MANUAL;
}

#ifdef NXL_PORTRAIT_EYE_GAP
static void restore_raw_gap(unsigned char *result)
{
    memcpy(result, &raw_gap_result.primary, sizeof(raw_gap_result.primary));
    memcpy(result + FD_MAIN, &raw_gap_result.main, sizeof(raw_gap_result.main));
    memcpy(result + FD_COUNT, &raw_gap_result.count, sizeof(raw_gap_result.count));
    result[FD_VALID] = raw_gap_result.valid;
    memcpy(result + FD_METER_Y, raw_gap_result.meter, sizeof(raw_gap_result.meter));
}
#endif

static void restore_private_result(unsigned char *result)
{
#ifdef NXL_PORTRAIT_EYE_GAP
    if (pending.from_gap) {
        restore_raw_gap(result);
        return;
    }
#endif
    memcpy(result + pending.face_offset, &pending.original, sizeof(pending.original));
}

static enum previous_box restore_previous(const unsigned char *published, unsigned char *result)
{
    /* t_Main advances FD_FRAME after publishing. Restore only our own result
     * in the private input before tracking the next frame. */
    enum previous_box history = NO_PREVIOUS_BOX;
    if (result && pending.result == published) {
        unsigned char *previous_face = result + pending.face_offset;
        if (memcmp(previous_face, &pending.published, sizeof(pending.published)) != 0) {
            history = STOCK_REPLACED_BOX;
        } else if (read_value(result, FD_FRAME) != pending.next_frame) {
            history = EYE_WITH_OTHER_FRAME;
        } else {
            restore_private_result(result);
            history = FACE_RESTORED;
        }
    }
    pending.result = NULL;
    return history;
}

#ifdef NXL_PORTRAIT_EYE_GAP
static bool hold_eye_gap(struct fd_work_owner *work, unsigned char *published,
                         unsigned char *image, unsigned frame, uint64_t now)
{
    if (!meter_luma || !meter_chroma || !track.valid || now >= track.expires || !normal_face_af())
        return false;
    struct eye_box face, target;
    eye_gap_attempts++;
    if (!portrait_gap_match(&eye_gap, image, frame, now, &face, &target))
        return false;

    unsigned char *data = work->result;
    memcpy(&raw_gap_result.primary, data, sizeof(raw_gap_result.primary));
    raw_gap_result.main = read_value(data, FD_MAIN);
    raw_gap_result.count = read_value(data, FD_COUNT);
    raw_gap_result.valid = data[FD_VALID];
    memcpy(raw_gap_result.meter, data + FD_METER_Y, sizeof(raw_gap_result.meter));

    const unsigned main = 0, count = 1;
    memcpy(data, &face, sizeof(face));
    memcpy(data + FD_MAIN, &main, sizeof(main));
    memcpy(data + FD_COUNT, &count, sizeof(count));
    data[FD_VALID] = 1;
    if (meter_luma(work, image, FD_WIDTH, FD_HEIGHT, data) ||
        meter_chroma(work, image, FD_WIDTH, FD_HEIGHT, data)) {
        restore_raw_gap(data);
        return false;
    }
    pending.result = published;
    pending.next_frame = frame + 1;
    pending.face_offset = 0;
    pending.original = face;
    pending.published = target;
    pending.from_gap = true;
    memcpy(data, &target, sizeof(target));
    return true;
}
#endif

#ifndef NXL_EYE_POINT_BACKEND
static void eye_rectangles(const unsigned char *result, struct eye_box eyes[2])
{
    memset(eyes, 0, 2 * sizeof(*eyes));
    if (result[0xd8] == 1)
        memcpy(&eyes[0], result + 0xc8, sizeof(*eyes));
    if (result[0x1a0] == 1)
        memcpy(&eyes[1], result + 0x190, sizeof(*eyes));
}
#endif

int portrait_run(void *instance, unsigned char *image, int width, int height, int tracking, int orientation);

struct publication_note {
    uint64_t observed_at;
    bool first_after_gap, moved, extended;
#ifdef NXL_PORTRAIT_EYES
    bool searched;
#endif
#ifdef NXL_PORTRAIT_FACE_HOLD
    bool eye_measured;
#endif
#ifdef NXL_EYE_YUNET
    bool filtered_jitter;
#endif
};

static void select_eye(void *instance, unsigned char *published, unsigned char *data,
                       unsigned char *image, int width, int height, bool active, int mode, int rc,
                       enum previous_box history, const struct eye_box previous[2],
                       struct publication_note *note)
{
    bool current = active && rc >= 0;
    unsigned faces = current ? read_value(data, FD_COUNT) : 0;
    unsigned main_face = current ? read_value(data, FD_MAIN) : 0;
    bool valid_main = valid_main_face(faces, main_face);
    if (!valid_main || data[FD_VALID] != 1) {
        enum loss_reason reason = GATE;
        if (current) {
            if (faces == 0) reason = NO_FACE;
            else if (valid_main) reason = VALID_FLAG;
            else if (faces > 1) reason = MULTIPLE;
        }
        if (reason == NO_FACE && track_owner == instance) {
            if (track.valid) gap_history[history]++;
            observe_zero_result(instance);
        } else {
            gap.owner = NULL;
        }
        lose_eye(reason, track_owner == instance && (reason == NO_FACE || reason == VALID_FLAG));
        end_eye_run(false);
        return;
    }

    uint64_t now = clock_ns();
    if (!now) {
        gap.owner = NULL;
        end_eye_run(false);
        return;
    }
    if (instance != track_owner) {
        last_loss = track_owner ? RESET : FIRST;
        motion.previous_at = motion.latest_at = 0;
        memset(&track, 0, sizeof(track));
        track_owner = instance;
#ifdef NXL_PORTRAIT_EYES
        portrait_side_reset(&portrait_eye);
        portrait_was_single = false;
#endif
    } else if (track.last_frame && now - track.last_frame > 1200000000ULL) {
        lose_eye(RESET, false);
#ifdef NXL_EYE_YUNET
        track.rate_streak = 0;
#endif
    }
#ifdef NXL_EYE_YUNET
    /* A different primary slot requires a new measurement, even for overlapping faces. */
    if (track.last_frame && track.main_face != main_face) {
        lose_eye(RESET, false);
        main_changes++;
    }
    track.main_face = main_face;
#endif
#ifdef NXL_PORTRAIT_EYES
    const uint64_t previous_frame = track.last_frame;
#endif
    track.last_frame = now;
    size_t face_offset = main_face * FD_FACE_STRIDE;
    struct eye_box face;
    memcpy(&face, data + face_offset, sizeof(face));
    /* The 64x64 landmark model still starts at 32px. Below that size,
     * use only a previously measured single eye, never resample or extend. */
    if(nxl_movie==0 && faces==1 && main_face==0 && track.valid && track.published_eye &&
       history==FACE_RESTORED && !pending.from_gap && now<track.expires &&
       eye_box_in_frame(face,width,height) && face.w>=29 && face.h>=29 &&
       (face.w<32 || face.h<32) && face.w<=48 && face.h<=48 &&
       eye_same_face(track.last_face,face)){
        struct eye_box match,held;
        unsigned seq=read_value(data,FD_FRAME);
        if(portrait_gap_match(&eye_gap,image,seq,now,&match,&held) &&
           eye_same_face(match,face) && eye_in_face(held,face)){
            pending.result=published;pending.next_frame=seq+1;pending.face_offset=0;
            pending.original=face;pending.published=held;pending.from_gap=false;
            memcpy(data,&held,sizeof held);
            note->observed_at=now;
            yn_note.small_hold=1;
            return;
        }
    }
    if (!eye_box_in_frame(face, width, height) || face.w < 32 || face.h < 32 ||
        face.w > 160 || face.h > 160) {
        gap.owner = NULL;
        lose_eye(BOUNDS, false);
        end_eye_run(false);
        return;
    }

    single_face_frames += faces == 1;
#ifdef NXL_EYE_YUNET
    multi_face_frames += faces > 1;
#endif
    bool first_after_gap = finish_zero_run(instance, now);
    bool same_position = eye_continuous(&motion, track.last_face, face, now);
#ifdef NXL_PORTRAIT_EYES
    int32_t eye_angle;
    memcpy(&eye_angle, data + FD_ANGLE + main_face * sizeof(eye_angle), sizeof(eye_angle));
    const bool refine = eye_angle >= -22 && eye_angle <= 22;
    const bool recent_single = refine && faces == 1 && portrait_was_single && previous_frame &&
                               now >= previous_frame && now-previous_frame <= 125000000ULL &&
                               portrait_same_single_face(track.last_face, face);
    portrait_was_single = faces == 1;
    if (!same_position && recent_single) {
        same_position = true;
        same_face_holds += track.valid;
    }
    if (!track.valid && recent_single && track.retry_pending && now < track.expires &&
        (last_loss == NO_FACE || last_loss == VALID_FLAG)) {
        /* A current, matching native face permits the old confirmed eye again.
         * A frame without a valid native face still publishes the stock result. */
        track.valid = true;
        short_face_returns++;
    }
    if (!refine || !same_position)
        portrait_side_reset(&portrait_eye);
#endif
    if (track.valid && !same_position)
        lose_eye(GEOMETRY, now < track.expires);
    if (track.retry_pending && now >= track.expires)
        track.retry_pending = false;
    /* A single discontinuity can be a false face. Two consecutive, consistent
     * primary face results at the new location may request a fresh eye there. */
    bool new_position = track.retry_pending && !same_position && track.candidate_valid &&
                        eye_continuous(&motion, track.candidate_face, face, now);
    motion.previous = motion.latest;
    motion.previous_at = motion.latest_at;
    motion.latest = face;
    motion.latest_at = now;
    track.candidate_valid = track.retry_pending && !same_position;
    if (track.candidate_valid)
        track.candidate_face = face;
    bool lost_position = !track.valid && (last_loss == GEOMETRY || last_loss == VALID_FLAG || last_loss == NO_FACE);
    bool trial_allowed = track.reduced_rate || lost_position;
#ifdef NXL_PORTRAIT_EYES
    trial_allowed |= refine;
#endif
    bool can_recheck = track.retry_pending && (same_position || new_position) && trial_allowed &&
                       now < track.next_sample;
    bool gap_return = can_recheck && !track.valid && last_loss == NO_FACE && same_position;
    bool spaced = now >= track.last_probe + EYE_RETRY_DELAY_NS &&
                  (!latest_early || now >= latest_early + EYE_RETRY_DELAY_NS);
    bool budget_open = !older_early || now >= older_early + EYE_SLOW_SAMPLE_NS;
    bool retry_window = can_recheck && spaced;
    bool retry = retry_window && budget_open && (gap_return || now >= track.retry_allowed_after);
    /* A longer hold must not push the next ordinary eye measurement back. */
    uint64_t refresh_delay = track.reduced_rate ? EYE_SLOW_SAMPLE_NS : EYE_HOLD_NS - EYE_REFRESH_LEAD_NS;
    bool due = now >= track.next_sample && (!track.valid || now >= track.confirmed_at + refresh_delay);
#ifdef NXL_PORTRAIT_EYES
    if (refine)
        due = now >= track.next_sample;
    /* Only refresh early on a real single-face displacement. No extra call
     * on an FD search frame or after a slow measurement. */
    if (nxl_movie!=1 && refine && faces==1 && same_position && track.valid && !track.reduced_rate &&
        !track.rate_streak && !track.retry_pending && track.last_probe &&
        now>=track.last_probe+150000000ULL && now<track.next_sample &&
        now<track.expires && previous_frame && now>previous_frame &&
        now-previous_frame<=100000000ULL &&
        (eye_abs(face.x-track.face.x)>face.w/3 || eye_abs(face.y-track.face.y)>face.h/3))
        due=true;
    if (note->searched && (due || retry)) {
        eye64_deferrals += refine;
        due = retry = false;
    }
#endif
    uint64_t publish_time = now;
#ifndef NXL_EYE_POINT_BACKEND
    struct eye_box eyes[2];
    eye_rectangles(data, eyes);
    if (memcmp(eyes, previous, sizeof(eyes)) && eye_choose(&track, face, eyes, now)) {
        native_hits++;
        track.retry_pending = false;
    } else
#else
    (void)previous;
#endif
    if (retry || due) {
#ifdef NXL_EYE_POINT_BACKEND
        int32_t angle;
        memcpy(&angle, data + FD_ANGLE + main_face * sizeof(angle), sizeof(angle));
        struct eye_point points[2];
#ifdef NXL_EYE_YUNET
#ifdef NXL_PORTRAIT_EYES
        bool measured;
#ifdef NXL_PORTRAIT_RECALL_TIMING
        struct portrait_clock eye_start = nxl_portrait_clock();
#endif
        if (refine) {
            measured = portrait_refine_eyes(image, face, points, NULL);
            eye64_calls++;
        } else {
            measured = eye_yunet_landmarks(image, width, height, face, angle, points);
        }
#else
        bool measured = eye_yunet_landmarks(image, width, height, face, angle, points);
#endif
#else
        bool measured = eye_mnp_landmarks(image, width, height, face, angle, points);
#endif
#else
        /* Keep the original FD object and metering statistics owned by stock.
         * SDIC_EyeDetection receives a one-face copy and the existing luma. */
        _Alignas(unsigned) unsigned char sample[FD_RESULT_BYTES];
        memcpy(sample, data, sizeof(sample));
        sample[0xd8] = sample[0x1a0] = 0;
        int result = stock_eye(image, width, height, sample);
#endif
        uint64_t end = clock_ns();
#ifdef NXL_PORTRAIT_RECALL_TIMING
        nxl_portrait_eye_elapsed(eye_start, end, refine);
#endif
        uint64_t elapsed = end >= now ? end - now : 0;
        publish_time = now + elapsed;
        track.last_probe = now;
        unsigned us = (unsigned)(elapsed / 1000u);
        if (us > peak_us)
            peak_us = us;
        detect_calls++;
#ifdef NXL_EYE_YUNET
        /* Wall time includes scheduling stalls. Require consecutive measurements
         * and allow the ordinary cadence to return once the load clears. */
        bool change_rate = end >= now && (track.reduced_rate ? elapsed <= EYE_FAST_CALL_NS :
                                                               elapsed > EYE_SLOW_CALL_NS);
        track.rate_streak = change_rate ? track.rate_streak + 1 : 0;
        if (track.rate_streak == EYE_RATE_STREAK) {
            track.reduced_rate = !track.reduced_rate;
            track.rate_streak = 0;
            reduced_entries += track.reduced_rate;
            reduced_exits += !track.reduced_rate;
        }
#else
        if (elapsed > EYE_SLOW_CALL_NS)
            track.reduced_rate = true;
#endif
#ifdef NXL_EYE_POINT_BACKEND
#ifdef NXL_PORTRAIT_EYES
        const unsigned selected = focus_eye_landmark(mode);
        struct eye_box preferred;
        const bool found = measured && points[selected].valid &&
            eye_box_at_point(face, points[selected].x, points[selected].y, &preferred);
        if (found)
            eye_confirm(&track, face, preferred, selected, now);
#else
        bool found = measured && eye_choose_points(&track, face, points, now);
#endif
#ifdef NXL_EYE_YUNET
        if (measured && points[0].valid && points[1].valid)
            both_points++;
        if (found) {
            track.upright_eye = angle >= -7 && angle <= 7;
#ifdef NXL_PORTRAIT_EYES
            track.upright_eye &= !refine;
#endif
        }
        if (found && track.side == 0)
            left_measurements++;
        if (found && track.side == 1)
            right_measurements++;
#endif
#else
        eye_rectangles(sample, eyes);
        bool found = result > 0 && eye_choose(&track, face, eyes, now);
#endif
#ifdef NXL_PORTRAIT_FACE_HOLD
        note->eye_measured = found;
#endif
        if (!found) {
            probe_misses++;
            if (!track.valid) last_loss = NO_EYE;
        }
        if (retry) {
            early_tries++;
            older_early = latest_early;
            latest_early = now;
            if (gap_return) {
                gap_probes++;
                gap_hits += found;
            }
            if (found)
                early_hits++;
            if (new_position) {
                move_tries++;
                move_hits += found;
            } else if (lost_position) {
                return_tries++;
                return_hits += found;
            }
            track.retry_allowed_after = now + EYE_RETRY_COOLDOWN_NS;
#ifdef NXL_PORTRAIT_EYES
            if (refine) track.retry_allowed_after = now + EYE_RETRY_DELAY_NS;
#endif
        }
        /* Keep the old expiry after a miss. Avoid a second call immediately after a failed gap probe. */
        uint64_t sample_delay = track.reduced_rate ? EYE_SLOW_SAMPLE_NS : EYE_SAMPLE_NS;
#ifdef NXL_PORTRAIT_EYES
        if (refine && !track.reduced_rate) sample_delay = 250000000ULL;
#endif
        if (!retry || found)
            track.next_sample = now + sample_delay;
        else if (gap_return && track.next_sample < now + EYE_RETRY_DELAY_NS)
            track.next_sample = now + EYE_RETRY_DELAY_NS;
        track.retry_pending = !found && !retry && track.reduced_rate && track.valid &&
                              now < track.expires && same_position;
#ifdef NXL_PORTRAIT_EYES
        if (refine)
            track.retry_pending = same_position && track.valid && now < track.expires &&
                                  (!found || portrait_eye.pending >= 0);
#endif
    }

    struct eye_box target;
    if (track.valid && publish_time >= track.expires) {
        eye_timeouts++;
        lose_eye(EXPIRED, false);
    }
    if (!portrait_eye_enabled() || !normal_face_af())
        lose_eye(GATE, false);
    if (eye_cached_target(&track, face, publish_time, &target)) {
#ifdef NXL_EYE_YUNET
        if (track.upright_eye)
            eye_align_box(face, track.side, &target);
        eye_minimum_focus_box(face, &target);
#ifdef NXL_PORTRAIT_STABILIZE
        const bool consecutive = track.published_eye && track.published_side == track.side &&
                                 motion.previous_at && now > motion.previous_at &&
                                 now - motion.previous_at <= 150000000ULL;
        note->filtered_jitter = portrait_stabilize_box(&eye_box_filter, motion.previous, face, &target, consecutive);
#else
        if (track.published_eye && track.published_side == track.side)
            note->filtered_jitter = eye_filter_box_jitter(face, pending.published, &target);
#endif
        track.published_eye = true;
        track.published_side = track.side;
#endif
        pending.result = published;
        pending.next_frame = read_value(data, FD_FRAME) + 1;
        pending.face_offset = face_offset;
        pending.original = face;
        pending.published = target;
#ifdef NXL_PORTRAIT_EYE_GAP
        pending.from_gap = false;
#endif
        /* The stock FD thread publishes this primary box to the RTOS after
         * the call. Its AF region conversion, motor control and timing are native. */
        memcpy(data + face_offset, &target, sizeof(target));
        note->first_after_gap = first_after_gap;
        note->moved = !eye_same_face(track.face, face);
        note->extended = track.reduced_rate &&
                         publish_time - track.confirmed_at >= EYE_SLOW_SAMPLE_NS + EYE_REFRESH_LEAD_NS;
    } else {
        end_eye_run(true);
        wait_frames[last_loss]++;
        if (retry_window && !retry)
            cooldown_frames++;
        if (gap_return && !spaced) gap_spacing_waits++;
        else if (gap_return && !budget_open) gap_budget_waits++;
    }
    note->observed_at = now;
}

static bool selection_enabled(const unsigned char *public_result)
{
    return !public_result[FD_SELF_SHOT] && !public_result[FD_SMILE] && !public_result[FD_WINK];
}

/* Emit the full LIBIF_FD_INFO layout used by the OEM detector, including its
 * per-record active byte. Keep attributes only for spatially matched rows.
 * Select and meter the actual output. */
/* Use the OEM secondary rectangle only after metering/selection. Strip
 * our pair on the private copy before the native tracker sees another frame. */
static struct {
 unsigned char *owner;
 struct eye_box parent,focus;
 int head;
} auxiliary;
static void remove_auxiliary(unsigned char *data,unsigned char *owner){
 if(auxiliary.owner==owner && read_value(data,FD_MAIN)==0 && read_value(data,FD_COUNT)==2 &&
    !memcmp(data,&auxiliary.focus,sizeof auxiliary.focus) &&
    !memcmp(data+FD_FACE_STRIDE,&auxiliary.parent,sizeof auxiliary.parent)){
  const unsigned one=1;
  if(auxiliary.head)memcpy(data,&auxiliary.parent,sizeof auxiliary.parent);
  memset(data+FD_FACE_STRIDE,0,FD_FACE_STRIDE);
  memcpy(data+FD_COUNT,&one,sizeof one);
 }
 auxiliary.owner=NULL;
}
static void add_auxiliary(unsigned char *data,unsigned char *owner,struct eye_box parent,int head){
 if(!eye_box_in_frame(parent,FD_WIDTH,FD_HEIGHT)||!data[FD_VALID]||
    read_value(data,FD_COUNT)!=1||read_value(data,FD_MAIN)!=0||!data[FD_SLOT_VALID])return;
 struct eye_box focus;
 memcpy(&focus,data,sizeof focus);
 if(!eye_box_in_frame(focus,FD_WIDTH,FD_HEIGHT)||focus.w*focus.h>=parent.w*parent.h)return;
 int x=focus.x+focus.w/2-parent.x,y=focus.y+focus.h/2-parent.y;
 if(x<0||y<0||x>=parent.w||y>=parent.h)return;
 auxiliary.parent=parent;auxiliary.focus=focus;auxiliary.head=head;auxiliary.owner=owner;
 const unsigned two=2,valid=1;
 memcpy(data+FD_FACE_STRIDE,&parent,sizeof parent);
 memcpy(data+FD_FACE_STRIDE+FD_SLOT_VALID,&valid,sizeof valid);
 memcpy(data+FD_COUNT,&two,sizeof two);
}
static bool publish_yunet_faces(struct fd_work_owner *owner, unsigned char *image, bool bird, bool reset, int mode, struct eye_box *parent)
{
    struct eye_box candidates[FD_FACE_LIMIT];
    const int count = bird ? bird_frame(image,candidates,reset,mode,parent) : nxl_portrait_face_boxes(candidates);
    if (count < 0)
        return false;

    unsigned char *data = owner->result;
    const unsigned old_count = read_value(data, FD_COUNT);
    const unsigned old_main = read_value(data, FD_MAIN);
    const unsigned count_word = (unsigned)count;
    const unsigned zero = 0;
    portrait_face_trace[TRACE_FRAMES]++;
    portrait_face_trace[TRACE_NATIVE_COUNT] = old_count;
    portrait_face_trace[TRACE_BOXES] = count_word;
    if (!count) {
        portrait_face_trace[TRACE_PRIMARY] = 0;
        portrait_face_trace[TRACE_EMPTY]++;
        if (old_count || data[FD_VALID])
            memset(data, 0, FD_RESULT_BYTES);
        return false;
    }
    /* A detector score reorder alone should not change the main face.
     * Require one unambiguous same-face match in the current frame. */
    if (count_word>1 && old_main<old_count && old_main<count_word) {
        const unsigned off=old_main*FD_FACE_STRIDE;
        struct eye_box prior;
        memcpy(&prior,data+off,sizeof prior);
        if (data[off+FD_SLOT_VALID] && eye_box_in_frame(prior,FD_WIDTH,FD_HEIGHT)) {
            unsigned hits=0, at=0;
            for (unsigned i=0;i<count_word;++i)
                if (eye_same_face(prior,candidates[i])) { ++hits; at=i; }
            if (hits==1 && at!=old_main) {
                struct eye_box tmp=candidates[at];
                candidates[at]=candidates[old_main];
                candidates[old_main]=tmp;
            }
        }
    }
    unsigned matched = 0;
    for (int i = 0; i < count; ++i) {
        const unsigned offset = (unsigned)i * FD_FACE_STRIDE;
        struct eye_box prior;
        memcpy(&prior, data + offset, sizeof prior);
        bool same_slot = (unsigned)i < old_count && data[offset + FD_SLOT_VALID] &&
                         eye_box_in_frame(prior, FD_WIDTH, FD_HEIGHT) &&
                         eye_same_face(prior, candidates[i]);
        if (!same_slot) {
            memcpy(data + FD_ANGLE + i*sizeof(unsigned), &zero, sizeof zero);
            data[offset + 0xd8] = data[offset + 0x1a0] = 0;
        } else {
            matched |= 1u << i;
        }
        memcpy(data + offset, &candidates[i], sizeof candidates[i]);
        memcpy(data + offset + FD_SLOT_VALID, &zero, sizeof zero);
        data[offset + FD_SLOT_VALID] = 1;
    }
    /* Remove inactive rectangles before publishing a reduced face count. */
    memset(data + count*FD_FACE_STRIDE, 0, (FD_FACE_LIMIT-count)*FD_FACE_STRIDE);
    memcpy(data + FD_COUNT, &count_word, sizeof count_word);
    data[FD_VALID] = 1;
    if (old_main >= count_word || !(matched & (1u << old_main))) {
        memcpy(data + FD_MAIN, &zero, sizeof zero);
        select_main_face(owner, FD_WIDTH, FD_HEIGHT, data);
    }
    meter_luma(owner, image, FD_WIDTH, FD_HEIGHT, data);
    meter_chroma(owner, image, FD_WIDTH, FD_HEIGHT, data);
    portrait_face_trace[TRACE_PRIMARY] = read_value(data, FD_MAIN);
    portrait_face_trace[TRACE_RESTORED] += !old_count;
    portrait_face_trace[TRACE_RESELECTED] += matched == 0;
    return true;
}

static bool same_frame(void *instance, unsigned char *published, unsigned frame)
{
    return face_result(instance) == published && read_value(published, FD_FRAME) == frame;
}

static void forget_publication(void)
{
    pending.result = NULL;
#ifdef NXL_PORTRAIT_EYE_GAP
    eye_gap.observed_at = 0;
#endif
#ifdef NXL_PORTRAIT_FACE_RECALL
    nxl_portrait_clear_recovery();
#endif
    gap.owner = NULL;
    lose_eye(RESET, false);
    end_eye_run(false);
}

void yn_animal_scope(const uint8_t *);
void bird_dispatch(int);
unsigned yn_local_calls(void);
/* No creation in the camera process. A diagnostic card provides a bounded
 * temporary sink. On the normal path probe file availability once per second. */
static int yn_sink(uint64_t now,int *extended){
 static uint64_t retry;
 static unsigned rows;
 if(!now||now<retry||rows>=12000)return -1;
 int flags=O_WRONLY|O_APPEND|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC;
 int fd=open("/tmp/yn169b2.csv",flags);
 *extended=fd>=0;
 if(fd<0)fd=open("/tmp/yn169.csv",flags);
 if(fd<0)retry=now+1000000000ULL;
 else rows++;
 return fd;
}
static void yn_line(int fd,const int *v,unsigned count){
 char line[768],*at=line;
 if(count>sizeof(line)/12)return;
 for(unsigned i=0;i<count;i++){
  unsigned n=(unsigned)v[i];char tmp[10];int k=0;
  if(v[i]<0){*at++='-';n=0u-n;}
  do{tmp[k++]=(char)('0'+n%10);n/=10;}while(n);
  while(k)*at++=tmp[--k];
  *at++=i+1==count?'\n':',';
 }
 (void)write(fd,line,(size_t)(at-line));close(fd);
}
/* R3: independent, low-rate evidence from inside the camera process.
 * A readable marker enables an application-owned tmp file. */
static void af_sample(int mode,int active,int width,int height,unsigned faces,
                      int face_out,int eye_out,int gap)
{
    static uint64_t next;
    static unsigned rows;
    uint64_t t=clock_ns();
    if (!t || t<next || rows>=3600) return;
    next=t+1000000000ULL;
    int marker=open("/tmp/yn166.on",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (marker<0) return;
    close(marker);
    int fd=open("/tmp/yn166.csv",O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0644);
    if(fd<0)return;
    char line[192];
    int n=snprintf(line,sizeof line,"%llu,%d,%d,%d,%d,%d,%u,%d,%d,%d,%u,%u,%u,%u,%u\n",
        (unsigned long long)(t/1000),mode,nxl_movie,active,width,height,faces,face_out,eye_out,gap,
        detect_calls,eye_frames,eye_gap_holds,portrait_face_trace[TRACE_SEARCHES],private_frames);
    if(n>0 && (unsigned)n<sizeof line && write(fd,line,(size_t)n)==n) {
        ++rows;
        next=t+100000000ULL;
    }
    close(fd);
}
int portrait_run(void *instance, unsigned char *image, int width, int height, int tracking, int orientation)
{

    unsigned char *published = face_result(instance);
    if (!published) {
#ifdef NXL_PORTRAIT_RECALL_TIMING
        (void)nxl_portrait_callback_begin(false);
#endif
        nxl_portrait_reset_face_filter();
        forget_publication();
        return stock_face(instance, image, width, height, tracking, orientation);
    }
    const int mode = portrait_mode();
    uint64_t yn_start=mode?clock_ns():0;
    yn_note=(struct yn_job_note){.kind=-1,.dir=-1};
    bool active = mode != focus_stock && image && width == FD_WIDTH && height == FD_HEIGHT &&
                  normal_face_af() && selection_enabled(published);
    bool bird = focus_is_wildlife(mode);
    if (bird) {
        active = active && nxl_movie==0 && ui_get(0x27a)!=6;
        if(!active) bird_invalidate();
    }
    nxl_sample_direction(active && nxl_movie==0);
    static int prior_mode;
    static void *prior_owner;
    const bool changed = prior_mode != mode || prior_owner != instance;
    prior_mode = mode;
    prior_owner = instance;
    if (changed)
        track_owner = NULL;
    if (!active || changed)
        nxl_portrait_reset_face_filter();
#ifdef NXL_PORTRAIT_EYE_GAP
    if (!active || track_owner != instance) eye_gap.observed_at = 0;
#endif
#ifdef NXL_PORTRAIT_RECALL_TIMING
    struct portrait_clock callback_start = nxl_portrait_callback_begin(active);
#endif
#ifdef NXL_PORTRAIT_FACE_RECALL
    if (!active || changed) nxl_portrait_clear_recovery();
#endif
    if (!active) af_sample(mode,0,width,height,0,0,0,0);
    if (!active && !pending.result && !auxiliary.owner) {
        gap.owner = NULL;
        lose_eye(GATE, false);
        end_eye_run(false);
        return stock_face(instance, image, width, height, tracking, orientation);
    }

    _Alignas(unsigned) unsigned char work[FD_SHARED_BYTES];
    struct fd_work_owner owner;
    unsigned char *real_history = (unsigned char *)instance + FD_HISTORY;
    const unsigned frame = read_value(published, FD_FRAME);
    memcpy(work, published, sizeof(work));
    memcpy(owner.history, real_history, sizeof(owner.history));
    owner.result = work;
#ifdef NXL_PORTRAIT_FACE_RECALL
    struct eye_box last_eyed_face = pending.original;
    size_t last_eyed_slot = pending.face_offset;
#endif
    remove_auxiliary(work,published);
    enum previous_box history = restore_previous(published, work);
    if (changed)
        forget_publication();
    struct eye_box previous[2] = {{0}};
#ifndef NXL_EYE_POINT_BACKEND
    if (active)
        eye_rectangles(work, previous);
#endif
#ifdef NXL_PORTRAIT_FACE
    if (active && !bird)
        nxl_portrait_begin(image, mode == focus_yunet_face);
#endif
    if(active && bird)yn_animal_scope(image);
    uint64_t before_native=active?clock_ns():0;
    int rc = stock_face(&owner, image, width, height, tracking, orientation);
    uint64_t after_native=active?clock_ns():0;
    if(active && bird)yn_animal_scope(NULL);
    unsigned native_count=read_value(work,FD_COUNT),ni=read_value(work,FD_MAIN);
    struct eye_box raw={0};
    if(rc>=0 && work[FD_VALID] && valid_main_face(native_count,ni))
        memcpy(&raw,work+ni*FD_FACE_STRIDE,sizeof raw);
#ifdef NXL_PORTRAIT_FACE
    if (active && !bird)
        nxl_portrait_end();
#endif
    if (!same_frame(instance, published, frame)) {
        discarded_publications++;
        forget_publication();
#ifdef NXL_PORTRAIT_RECALL_TIMING
        nxl_portrait_callback_elapsed(callback_start);
#endif
        return rc;
    }

    struct eye_box parent={0};
    bool face_published = false;
    if (active && (bird || mode == focus_yunet_face) && portrait_mode() == mode && normal_face_af() &&
        selection_enabled(published) && rc >= 0)
        face_published = publish_yunet_faces(&owner, image, bird, changed,mode,&parent);

    struct publication_note note = {0};
#ifdef NXL_PORTRAIT_EYES
    note.searched = active && nxl_portrait_searched();
#endif
    const bool active_now = active && focus_is_eye(mode) && portrait_enabled() &&
                            portrait_eye_enabled() && selection_enabled(published);
#ifdef NXL_PORTRAIT_EYE_GAP
    const bool raw_no_face = active_now && rc >= 0 && read_value(work, FD_COUNT) == 0;
    bool bridged = false;
    if (raw_no_face && history == FACE_RESTORED && track_owner == instance && eye_gap.observed_at) {
        const uint64_t now = clock_ns();
        bridged = hold_eye_gap(&owner, published, image, frame, now);
        if (bridged) note.observed_at = now;
    }
    if (!bridged)
#endif
        select_eye(instance, published, work, image, width, height, active_now, mode, rc, history, previous, &note);
    if (!same_frame(instance, published, frame) ||
        (active && (portrait_mode()!=mode || (bird && (!normal_face_af() || !selection_enabled(published)))))) {
        if(bird)bird_dispatch(0);
        discarded_publications++;
        forget_publication();
#ifdef NXL_PORTRAIT_RECALL_TIMING
        nxl_portrait_callback_elapsed(callback_start);
#endif
        return rc;
    }
    if (pending.result && (!portrait_eye_enabled() || !normal_face_af() || !selection_enabled(published))) {
        restore_private_result(work);
        forget_publication();
    }

    unsigned faces = read_value(work, FD_COUNT);
    unsigned main_face = read_value(work, FD_MAIN);
#ifdef NXL_PORTRAIT_FACE_RECALL
    if (pending.result) {
#ifdef NXL_PORTRAIT_FACE_HOLD
        if (faces == 1) {
#ifdef NXL_PORTRAIT_EYE_GAP
            if (!bridged)
#endif
                nxl_portrait_keep_face(&pending.original, note.observed_at, note.eye_measured);
        } else
#endif
            nxl_portrait_clear_recovery();
    } else if (active_now && rc >= 0 && history == FACE_RESTORED && track_owner == instance &&
               selection_enabled(published) &&
               (last_loss == NO_FACE || last_loss == VALID_FLAG || last_loss == GEOMETRY ||
                last_loss == NO_EYE || last_loss == EXPIRED) &&
               (!valid_main_face(faces, main_face) || work[FD_VALID] != 1 ||
                main_face * FD_FACE_STRIDE == last_eyed_slot)) {
        nxl_portrait_request_recovery(&last_eyed_face, note.observed_at ? note.observed_at : clock_ns());
    }
#endif
#ifdef NXL_PORTRAIT_EYE_GAP
    if (pending.result && faces == 1) {
        if (bridged) eye_gap_holds++;
        else if (!yn_note.small_hold && meter_luma && meter_chroma)
            portrait_gap_remember(&eye_gap, image, pending.original, pending.published, frame, note.observed_at);
    } else {
        eye_gap.observed_at = 0;
    }
#endif

    if(active && nxl_movie==0 && faces==1 && main_face==0 && portrait_mode()==mode){
        if(bird && face_published && parent.w)
            add_auxiliary(work,published,parent,1);
        else if(active_now && pending.result)
            add_auxiliary(work,published,pending.original,0);
    }
    /* Keep producer history full-face. Copy only the stock-owned payload,
     * tracking counter and Y/Cb/Cr. Mode flags and the producer's sequence
     * are independently owned. The public primary changes only to its final
     * value, before the native worker advances the frame sequence. */
    memcpy(real_history, owner.history, sizeof(owner.history));
    size_t primary = valid_main_face(faces, main_face) ? main_face * FD_FACE_STRIDE : 0;
    size_t after_primary = primary + sizeof(struct eye_box);
    if (primary)
        memcpy(published, work, primary);
    memcpy(published + after_primary, work + after_primary, FD_RESULT_BYTES - after_primary);
    memcpy(published + FD_TRACK_COUNT, work + FD_TRACK_COUNT, sizeof(unsigned));
    memcpy(published + FD_METER_Y, work + FD_METER_Y, 3 * sizeof(unsigned));
    __atomic_thread_fence(__ATOMIC_RELEASE);
    if (memcmp(published + primary, work + primary, sizeof(struct eye_box)))
        memcpy(published + primary, work + primary, sizeof(struct eye_box));
    __atomic_thread_fence(__ATOMIC_RELEASE);
    private_frames++;
    uint64_t published_at=active?clock_ns():0;
    int extended=0;
    int sink=active?yn_sink(yn_start,&extended):-1;
    if(sink>=0){
        struct eye_box final={0},outer={0};
        int visible=rc>=0 && work[FD_VALID] && valid_main_face(faces,main_face);
        if(visible)memcpy(&final,work+primary,sizeof final);
        if(visible && pending.result)outer=pending.original;
        else if(visible && bird)outer=parent;
        uint64_t end=published_at;
        const int values[]={
          (int)(yn_start/1000000ULL),mode,(int)frame,tracking,
          (int)((after_native-before_native)/1000),(int)((end-yn_start)/1000),
          (int)native_count,raw.x,raw.y,raw.w,raw.h,
          bird?-1:(int)yn_local_calls(),bird?-1:nxl_portrait_searched(),bird?-1:nxl_portrait_submitted(),
          (int)portrait_face_trace[TRACE_SEARCHES],note.eye_measured,
          mode==focus_yunet_face?nxl_face_bridge_used():bridged,(int)faces,
          final.x,final.y,final.w,final.h,outer.w>0,outer.x,outer.y,outer.w,outer.h,
          yn_note.kind,yn_note.dir,yn_note.elapsed,yn_note.head_ms,yn_note.age,yn_note.n,
          yn_note.score,yn_note.head_score,yn_note.accepted,yn_note.queued-1,yn_note.predicted,yn_note.wide,yn_note.quiet,
          yn_note.rescue, yn_note.reject, yn_note.result_id, yn_note.next_id, yn_note.wake_ms, yn_note.run_ms, yn_note.done_ms, yn_note.still_ms, yn_note.skip_full, yn_note.skip_local, yn_note.small_hold, yn_note.ref_x, yn_note.ref_y, yn_note.ref_w, yn_note.ref_h, yn_note.det_x, yn_note.det_y, yn_note.det_w, yn_note.det_h, yn_note.texture
        };
        _Static_assert(sizeof values/sizeof *values==60,"tracking schema");
        yn_line(sink,values,extended?sizeof values/sizeof *values:40);
    }
    if (active) af_sample(mode,1,width,height,faces,face_published,pending.result!=NULL,
        mode==focus_yunet_face ? nxl_face_bridge_used() : bridged);
    if (active && ((!bird && nxl_portrait_submitted()) || face_published))
        portrait_progress("YUNET_FACE_USED");
    if (pending.result) {
        portrait_progress("ACTIVE");
        eye_frames++;
        previous_eye = true;
        gap_first_hits += note.first_after_gap;
        motion_frames += note.moved;
        extended_hold_frames += note.extended;
    }
#ifdef NXL_EYE_YUNET
    roi_jitter_frames += pending.result && note.filtered_jitter;
    multi_eye_frames += pending.result && faces > 1;
#ifdef NXL_PORTRAIT_EYE_GAP
    if (raw_no_face)
#else
    if (active && rc >= 0 && faces == 0)
#endif
        no_face_frames++;
#ifdef NXL_PORTRAIT_RECALL_TIMING
    nxl_portrait_callback_elapsed(callback_start);
#endif
    uint64_t observed_at = note.observed_at ? note.observed_at : active ? clock_ns() : 0;
    if (observed_at && observed_at >= next_report) {
        memset(&last_publication, 0, sizeof(last_publication));
        last_publication.faces = rc >= 0 ? faces : 0;
        last_publication.main_face = -1;
        if (rc >= 0 && work[FD_VALID] == 1 && valid_main_face(faces, main_face)) {
            last_publication.main_face = (int)main_face;
            memcpy(&last_publication.face, work + primary, sizeof(last_publication.face));
        }
        if (pending.result) {
            last_publication.face = pending.original;
            last_publication.target = pending.published;
            last_publication.side = track.side + 1;
            report("ACTIVE", observed_at);
        } else if (last_publication.main_face >= 0) {
            report("FACE_ONLY", observed_at);
        } else {
            report("FACE_UNAVAILABLE", observed_at);
        }
    }
#else
    if (note.observed_at && note.observed_at >= next_report)
        report(eye_frames ? "ACTIVE" : "FACE_ONLY", note.observed_at);
#endif
    /* Releasing the semaphore can immediately preempt this single-core
     * producer. Publish all AF data and diagnostics before waking it. */
    if(active && bird)bird_dispatch(portrait_mode()==mode?mode:0);
    return rc;
}
