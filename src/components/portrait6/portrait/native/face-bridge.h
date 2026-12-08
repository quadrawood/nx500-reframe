#ifndef NX500_NATIVE_FACE_BRIDGE_H
#define NX500_NATIVE_FACE_BRIDGE_H

#include <stdbool.h>
#include <stdint.h>

enum portrait_trace_field {
    TRACE_MAGIC, TRACE_FRAMES, TRACE_NATIVE_COUNT, TRACE_BOXES, TRACE_PRIMARY,
    TRACE_EMPTY, TRACE_RESTORED, TRACE_RESELECTED, TRACE_SEARCHES, TRACE_LAST_US,
    TRACE_MAX_US, TRACE_SMALL_SEARCHES, TRACE_TURN, TRACE_TURN_HINTS, TRACE_TURN_HITS,
    TRACE_FAST_SEARCHES, TRACE_LENGTH
};
extern volatile uint32_t portrait_face_trace[TRACE_LENGTH];

struct portrait_timing {
    unsigned samples, wall_p50_ms, wall_p95_ms, wall_peak_us, over_30ms;
    unsigned cpu_samples, cpu_p95_ms;
};

struct portrait_clock { uint64_t wall, cpu; };

void nxl_portrait_begin(const uint8_t *frame, bool face_only);
void nxl_portrait_reset_face_filter(void);
void nxl_portrait_end(void);
struct eye_box;
int nxl_portrait_face_boxes(struct eye_box *boxes);
bool nxl_portrait_searched(void);
struct portrait_timing nxl_portrait_timing(void);
#ifdef NXL_PORTRAIT_FACE_RECALL
void nxl_portrait_request_recovery(const struct eye_box *face, uint64_t now);
void nxl_portrait_clear_recovery(void);
#endif
#ifdef NXL_PORTRAIT_FACE_HOLD
void nxl_portrait_keep_face(const struct eye_box *face, uint64_t now, bool measured);
#endif
#ifdef NXL_PORTRAIT_RECALL_TIMING
struct portrait_clock nxl_portrait_clock(void);
void nxl_portrait_eye_elapsed(struct portrait_clock start, uint64_t wall_done, bool refined);
struct portrait_clock nxl_portrait_callback_begin(bool active);
void nxl_portrait_callback_elapsed(struct portrait_clock start);
int nxl_portrait_format_timing(char *out, unsigned capacity);
#endif

#endif
