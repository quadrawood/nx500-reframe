/* SPDX-License-Identifier: AGPL-3.0-only */
#pragma once

#include "../../tracking/luma_match.h"

enum { FACE_FILTER_GAP_NS = 600000000, SEARCH_IDLE_NS = 85000000, SEARCH_LOCKED_NS = 145000000,
       SEARCH_FAST_SPACING_NS = 15000000, SEARCH_FAST_MAX_COST_NS = 70000000,
       SEARCH_FAST_REFILL_NS = 1200000000, SEARCH_FAST_LIMIT = 5, SEARCH_FAST_DISCOVERY_LIMIT = 8,
       FACE_TEMPLATE_LIMIT = 3 };

struct face_search_cursor {
    unsigned search_step, locked_step, fallback_step, discovery_attempts;
};

struct face_template {
    struct native_box box;
    struct pattern appearance, detail;
    int dx, dy;
};

static _Thread_local struct {
    struct face_template entries[FACE_TEMPLATE_LIMIT];
    unsigned count;
    struct face_search_cursor cursor;
    uint64_t verified_at, next_search;
    uint64_t last_search_end, last_search_cost, last_advance, peeked_deadline;
    unsigned fast_used;
    enum portrait_turn turn;
    bool local_lost, lost_previous;
} face_filter;

/* The central and edge tiles place more model samples on a face without
 * enlarging the graph. One view is evaluated per scheduled search. */
static const struct portrait_view discovery[] = {
    {129, 86, 270, 180}, {168, 112, 192, 128},
    {0, 86, 270, 180}, {258, 86, 270, 180},
    {129, 172, 270, 180}, {129, 0, 270, 180},
    {0, 0, 528, 352},
    {0, 172, 270, 180}, {258, 172, 270, 180},
    {0, 0, 270, 180}, {258, 0, 270, 180},
};

struct oriented_view {
    struct portrait_view view;
    enum portrait_turn turn;
};

static const struct portrait_view vertical_tiles[] = {
    {174,41,180,270}, {0,41,180,270}, {348,41,180,270},
    {174,0,180,270}, {174,82,180,270},
    {0,0,180,270}, {348,0,180,270}, {0,82,180,270}, {348,82,180,270},
};

static struct oriented_view next_discovery(bool locked)
{
    struct face_search_cursor *cursor=&face_filter.cursor;
    const unsigned horizontal_count=sizeof discovery/sizeof *discovery;
    const unsigned vertical_count=sizeof vertical_tiles/sizeof *vertical_tiles;
    if (locked) {
        const enum portrait_turn turn=face_filter.turn;
        if (turn==portrait_cw || turn==portrait_ccw)
            return (struct oriented_view){vertical_tiles[cursor->search_step++%vertical_count],turn};
        return (struct oriented_view){discovery[cursor->search_step++%horizontal_count],turn};
    }
    const unsigned attempted=cursor->discovery_attempts++;
    if (attempted<4 || (attempted&1))
        return (struct oriented_view){discovery[cursor->search_step++%horizontal_count],portrait_upright};
    const unsigned step=cursor->fallback_step++;
    const unsigned tile=step/3;
    const enum portrait_turn turn=step%3==0 ? portrait_cw : step%3==1 ? portrait_ccw : portrait_inverted;
    if (turn==portrait_inverted)
        return (struct oriented_view){discovery[tile%horizontal_count],turn};
    return (struct oriented_view){vertical_tiles[tile%vertical_count],turn};
}

static void clear_face_filter(void)
{
    face_filter.count = 0;
    face_filter.verified_at = 0;
    face_filter.next_search = 0;
    face_filter.cursor = (struct face_search_cursor){0};
    face_filter.turn = portrait_upright;
    face_filter.local_lost = false;
    face_filter.lost_previous = false;
}

static struct eye_box as_eye_box(struct native_box box)
{
    return (struct eye_box){box.x, box.y, box.width, box.height};
}

#include "face-turn.h"

static int stable_edge(int before, int measured, int motion_limit)
{
    int delta = measured - before;
    if (abs(delta) <= 3)
        return before;
    if (abs(delta) >= motion_limit)
        return measured;
    return before + delta / 2;
}

static struct native_box stable_face_box(struct native_box before, struct native_box measured)
{
    const int limit = eye_limit((before.width < before.height ? before.width : before.height) / 6, 8, 20);
    const int left = stable_edge(before.x, measured.x, limit);
    const int top = stable_edge(before.y, measured.y, limit);
    const int right = stable_edge(before.x + before.width, measured.x + measured.width, limit);
    const int bottom = stable_edge(before.y + before.height, measured.y + measured.height, limit);
    if (right-left < 18 || bottom-top < 18)
        return measured;
    return (struct native_box){left, top, right-left, bottom-top};
}

static void remember_faces(const uint8_t *frame, uint64_t now, enum portrait_turn turn)
{
    unsigned used = 0;
    for (unsigned i = 0; i < scope.box_count; ++i) {
        unsigned best = face_filter.count, overlap = 49;
        for (unsigned j = 0; j < face_filter.count; ++j) {
            if (used & (1u << j))
                continue;
            const struct face_template *entry = &face_filter.entries[j];
            struct eye_box previous = as_eye_box(entry->box);
            previous.x += entry->dx;
            previous.y += entry->dy;
            unsigned match = face_overlap(as_eye_box(scope.boxes[i]), previous);
            if (match > overlap) {
                best = j;
                overlap = match;
            }
        }
        if (best < face_filter.count) {
            used |= 1u << best;
            const struct face_template *entry = &face_filter.entries[best];
            struct native_box previous = entry->box;
            previous.x += entry->dx;
            previous.y += entry->dy;
            scope.boxes[i] = stable_face_box(previous, scope.boxes[i]);
        }
    }
    face_filter.count = scope.box_count < FACE_TEMPLATE_LIMIT ? scope.box_count : FACE_TEMPLATE_LIMIT;
    face_filter.verified_at = now;
    face_filter.turn = turn;
    face_filter.local_lost = false;
    face_filter.lost_previous = false;
    if (face_filter.fast_used && now >= face_filter.last_advance &&
        now - face_filter.last_advance >= SEARCH_FAST_REFILL_NS)
        face_filter.fast_used = 0;
    for (unsigned i = 0; i < face_filter.count; ++i) {
        const struct native_box box = scope.boxes[i];
        struct face_template *entry = &face_filter.entries[i];
        entry->box = box;
        entry->dx = entry->dy = 0;
        entry->appearance = luma_pattern(frame, FRAME_WIDTH, FRAME_HEIGHT,
            box.x + .5f*box.width, box.y + .5f*box.height, box.width, box.height);
        entry->detail = luma_pattern(frame, FRAME_WIDTH, FRAME_HEIGHT,
            box.x + .5f*box.width, box.y + .35f*box.height, .68f*box.width, .48f*box.height);
    }
}

static struct portrait_view turn_recovery_view(struct eye_box face, enum portrait_turn turn)
{
    if (turn==portrait_cw || turn==portrait_ccw) {
        const int scaled_height=face.h*4/3;
        const int half=eye_limit(scaled_height>face.w?scaled_height:face.w,64,FRAME_HEIGHT/3);
        const int width=2*half, height=3*half;
        return (struct portrait_view){eye_limit(face.x+(face.w-width)/2,0,FRAME_WIDTH-width),
            eye_limit(face.y+(face.h-height)/2,0,FRAME_HEIGHT-height),width,height};
    }
    return recovery_view(face);
}

static bool carry_face(const uint8_t *frame, struct face_template *entry, struct native_box *box)
{
    int x, y, detail_x, detail_y;
    const struct pattern *outer = &entry->appearance, *inner = &entry->detail;
    if (luma_align(outer, frame, entry->dx, entry->dy, 9, &x, &y) < .86f)
        return false;
    int dx = x - outer->x, dy = y - outer->y;
    if (luma_align(inner, frame, dx, dy, 3, &detail_x, &detail_y) < .84f ||
        abs(detail_x-inner->x-dx) > 3 || abs(detail_y-inner->y-dy) > 3)
        return false;
    *box = entry->box;
    box->x += dx;
    box->y += dy;
    if (!eye_box_in_frame(as_eye_box(*box), FRAME_WIDTH, FRAME_HEIGHT))
        return false;
    entry->dx = dx;
    entry->dy = dy;
    return true;
}

static void prepare_face_frame(const uint8_t *frame)
{
    scope.fresh = false;
    if (!model && enroll)
        model = portrait_alloc();
    const uint64_t now = sample_clock(CLOCK_MONOTONIC);
    if (!model || !now) {
        scope.face_only = false;
        scope.frame = NULL;
        return;
    }
    scope.prepared = true;
    if (face_filter.verified_at && (now<face_filter.verified_at ||
                                   now-face_filter.verified_at>FACE_FILTER_GAP_NS))
        clear_face_filter();

    struct native_box tracked[FACE_TEMPLATE_LIMIT];
    unsigned carried = 0;
    for (unsigned i = 0; i < face_filter.count; ++i)
        if (carry_face(frame, &face_filter.entries[i], &tracked[carried]))
            ++carried;
    const bool due = now >= face_filter.next_search;
    const uint64_t deadline = face_filter.next_search;
    /* A spare callback can preview the next window. Failed previews leave its
     * normal appointment intact. Two lost callbacks debounce a tracked face. */
    const bool advance = !due && !carried && face_filter.fast_used < SEARCH_FAST_LIMIT &&
        (face_filter.count ? face_filter.lost_previous : face_filter.cursor.discovery_attempts < SEARCH_FAST_DISCOVERY_LIMIT) &&
        deadline!=face_filter.peeked_deadline && deadline-now>=face_filter.last_search_cost &&
        face_filter.last_search_end && now >= face_filter.last_search_end &&
        now - face_filter.last_search_end >= SEARCH_FAST_SPACING_NS &&
        face_filter.last_search_cost <= SEARCH_FAST_MAX_COST_NS;
    face_filter.lost_previous = face_filter.count && !carried;
    if (due || advance) {
        const struct face_search_cursor saved = face_filter.cursor;
        const bool was_local_lost = face_filter.local_lost;
        if (advance) {
            ++face_filter.fast_used;
            face_filter.last_advance = now;
            face_filter.peeked_deadline = deadline;
            portrait_face_trace[TRACE_FAST_SEARCHES]++;
        }
        const uint64_t started=sample_clock(CLOCK_MONOTONIC);
        struct portrait_box boxes[FACE_CAPACITY];
        struct oriented_view search;
        bool targeted=face_filter.count==1 && (carried || !face_filter.local_lost) &&
                      face_filter.cursor.locked_step++%3!=2;
        struct eye_box anchor={0};
        enum portrait_turn predicted=face_filter.turn;
        const bool rolled=!carried && face_filter.count==1 &&
            rotated_anchor(frame,&face_filter.entries[0],face_filter.turn,&anchor,&predicted);
        if (rolled) {
            targeted=true;
            search=(struct oriented_view){turn_recovery_view(anchor,predicted),predicted};
        } else if (targeted) {
            anchor=as_eye_box(carried ? tracked[0] : face_filter.entries[0].box);
            search=(struct oriented_view){turn_recovery_view(anchor,face_filter.turn),face_filter.turn};
        } else {
            search=next_discovery(carried!=0);
        }
        const unsigned found = portrait_search_checked(model,frame,&search.view,boxes,search.turn);
        unsigned kept = 0;
        for (unsigned i=0; i<found; ++i) {
            /* An extra probe cannot publish a marginal observation before the
             * normal search. Confidence is the fixed-point product of two heads. */
            if (!advance || boxes[i].score >= UINT32_C(1546141041))
                boxes[kept++] = boxes[i];
        }
        store_boxes(boxes, kept);
        const uint64_t measured=sample_clock(CLOCK_MONOTONIC);
        portrait_face_trace[TRACE_SEARCHES]++;
        const unsigned usec=measured>=started && started ? (unsigned)((measured-started)/1000) : 0;
        portrait_face_trace[TRACE_LAST_US]=usec;
        if (usec>portrait_face_trace[TRACE_MAX_US])
            portrait_face_trace[TRACE_MAX_US]=usec;
        portrait_face_trace[TRACE_SMALL_SEARCHES]+=search.view.width*search.view.height<=192*128;
        portrait_face_trace[TRACE_TURN_HINTS]+=rolled;
        if (targeted) {
            struct eye_box match;
            if (matching_face(&anchor, 30, &match, false))
                enroll_one_face(match);
            else {
                scope.box_count = 0;
                face_filter.local_lost = !carried;
            }
        }
        scope.fresh = scope.box_count != 0;
        portrait_face_trace[TRACE_TURN_HITS]+=rolled && scope.fresh;
        const uint64_t done = sample_clock(CLOCK_MONOTONIC);
        const uint64_t elapsed = done >= now ? done-now : 0;
        face_filter.last_search_end = done >= now ? done : 0;
        face_filter.last_search_cost = elapsed;
        /* Budget at most one inference per callback and back off under load. */
        if (advance && !scope.fresh) {
            face_filter.cursor = saved;
            face_filter.local_lost = was_local_lost;
        } else {
            const uint64_t interval = (scope.fresh || carried) ? SEARCH_LOCKED_NS : SEARCH_IDLE_NS;
            const uint64_t scheduled = advance ? deadline : now;
            face_filter.next_search = scheduled + interval + (elapsed < 120000000 ? elapsed : 120000000);
        }
        if (scope.fresh) {
            remember_faces(frame, now,search.turn);
            portrait_face_trace[TRACE_TURN]=search.turn;
            return;
        }
    }
    memcpy(scope.boxes, tracked, carried * sizeof(tracked[0]));
    scope.box_count = carried;
}
