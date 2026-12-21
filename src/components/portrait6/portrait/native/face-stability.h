/* SPDX-License-Identifier: AGPL-3.0-only */
#pragma once

#include "../../tracking/luma_match.h"

enum { FACE_FILTER_GAP_NS = 600000000, SEARCH_IDLE_NS = 85000000, SEARCH_LOCKED_NS = 145000000,
       SEARCH_FAST_SPACING_NS = 15000000, SEARCH_FAST_MAX_COST_NS = 70000000,
       SEARCH_FAST_REFILL_NS = 1200000000, SEARCH_FAST_LIMIT = 5, SEARCH_FAST_DISCOVERY_LIMIT = 8,
       FACE_TEMPLATE_LIMIT = 3 };

int nxl_direction(void);
struct face_search_cursor {
    unsigned search_step, locked_step, outer_step, fallback_step, discovery_attempts;
    unsigned hint_code, hint_step, hint_outer;
};

struct face_template {
    struct native_box box;
    struct pattern appearance, detail;
    int dx, dy;
};

extern _Thread_local int nxl_movie;
static _Thread_local struct {
    struct face_template recent;
    uint64_t last_good;
    unsigned streak,misses;
    bool bridging;
    struct face_template entries[FACE_TEMPLATE_LIMIT];
    unsigned count;
    struct face_search_cursor cursor;
    uint64_t verified_at, next_search;
    uint64_t last_search_end, last_search_cost, last_advance, peeked_deadline;
    unsigned fast_used;
    uint64_t cooldown_until;
    enum portrait_turn turn;
    bool local_lost, lost_previous;
    struct portrait_view confirmed_view;
    bool retry_confirmed;
    struct { int angle, velocity, x, y; bool active, settled; } roll;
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
    int hint=nxl_direction();
    if (hint>=0 && hint<4) {
        if(cursor->hint_code!=(unsigned)hint+1){
            cursor->hint_code=(unsigned)hint+1;cursor->hint_step=cursor->hint_outer=0;
        }
        unsigned n=cursor->hint_step++,phase=n%6;
        unsigned dir=(unsigned)hint;
        if(phase==3) {
            static const unsigned alternate[]={2,1,3};
            dir=(dir+alternate[(n/6)%3])&3;
        }
        if(dir&1){
            if(phase==1)return (struct oriented_view){{200,80,128,192},(enum portrait_turn)dir};
            unsigned i=(phase==0||phase==3||phase==4)?0:1+cursor->hint_outer++%(vertical_count-1);
            return (struct oriented_view){vertical_tiles[i],(enum portrait_turn)dir};
        }
        static const unsigned outer_order[]={6,2,3,4,5,7,8,9,10};
        unsigned i=phase==1?1:(phase==2||phase==5)?outer_order[cursor->hint_outer++%9]:0;
        return (struct oriented_view){discovery[i],(enum portrait_turn)dir};
    }
    cursor->hint_code=0;
    /* After the initial orientation sweep, interleave central views with
     * edges, the full frame and all alternate orientations. Keep a separate
     * phase for each so no tile starves on a long empty scene. */
    if (attempted>=14 && face_filter.last_search_cost>0 &&
        face_filter.last_search_cost<=30000000) {
        static const unsigned outer[]={2,3,4,5,6,7,8,9,10};
        const unsigned phase=(attempted-14)%6;
        unsigned idx;
        if (phase!=3) {
            if (phase==0 || phase==4) idx=0;
            else if (phase==2) idx=1;
            else idx=outer[cursor->outer_step++%(sizeof outer/sizeof *outer)];
            return (struct oriented_view){discovery[idx],portrait_upright};
        }
    } else if (attempted<4 || (attempted&1))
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
    face_filter.streak=face_filter.misses=0;
    face_filter.last_good=0;
    face_filter.bridging=false;
    face_filter.count = 0;
    face_filter.roll.active = false;
    face_filter.roll.settled = false;
    face_filter.retry_confirmed = false;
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
    face_filter.roll.active = false;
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

static bool carry_near_face(const uint8_t *frame, struct face_template *entry, struct native_box *box)
{
    int x, y, detail_x, detail_y;
    const struct pattern *outer = &entry->appearance, *inner = &entry->detail;
    bool fast = false;
    if (luma_align(outer, frame, entry->dx, entry->dy, 9, &x, &y) < .86f) {
        /* One outer ring only on failure, with stricter two-patch agreement.
         * Keep the normal 7x7 sampling on slow motion. */
        if (entry->box.width < 48 || entry->box.height < 48 ||
            outer->energy < T_N*T_N*12)
            return false;
        const int px = outer->x + entry->dx, py = outer->y + entry->dy;
        float best = -1.f, quality = 0.f;
        for (int j = -15; j <= 15; j += 5)
            for (int i = -15; i <= 15; i += 5)
                if (abs(i) >= 10 || abs(j) >= 10)
                    consider(outer, frame, px+i, py+j, px, py, &x, &y, &best, &quality);
        if (quality < .65f)
            return false;
        const int cx = x, cy = y;
        for (int j = -2; j <= 2; ++j)
            for (int i = -2; i <= 2; ++i)
                consider(outer, frame, cx+i, cy+j, px, py, &x, &y, &best, &quality);
        if (quality < .91f)
            return false;
        fast = true;
    }
    int dx = x - outer->x, dy = y - outer->y;
    if (luma_align(inner, frame, dx, dy, 3, &detail_x, &detail_y) < (fast ? .90f : .84f) ||
        abs(detail_x-inner->x-dx) > (fast ? 2 : 3) || abs(detail_y-inner->y-dy) > (fast ? 2 : 3))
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

static bool carry_face(const uint8_t *frame, struct face_template *entry,
                       struct native_box *box, bool wide)
{
    if (carry_near_face(frame,entry,box)) return true;
    if (!wide || entry->box.width<36 || entry->box.height<36) return false;
    int x,y,ex,ey;
    const int reach=entry->box.width>=54 && entry->box.height>=54 ? 24 : 18;
    if (!luma_wide_pair(&entry->appearance,&entry->detail,frame,entry->dx,
                        entry->dy,reach,&x,&y,&ex,&ey)) return false;
    const int dx=x-entry->appearance.x,dy=y-entry->appearance.y;
    *box=entry->box;
    box->x+=dx;
    box->y+=dy;
    if (!eye_box_in_frame(as_eye_box(*box),FRAME_WIDTH,FRAME_HEIGHT)) return false;
    entry->dx=dx;
    entry->dy=dy;
    return true;
}

/* Remember only genuine single-subject tracking samples. Never train the
 * template on a bridged box or extend the detector verification deadline. */
static void recent_face(const uint8_t *frame, struct native_box b, uint64_t now)
{
    struct face_template *r=&face_filter.recent;
    bool adjacent=face_filter.last_good && now>face_filter.last_good &&
        now-face_filter.last_good<=90000000 && !face_filter.misses &&
        face_overlap(as_eye_box(r->box),as_eye_box(b))>=55;
    face_filter.streak=adjacent ? (face_filter.streak<4?face_filter.streak+1:4) : 1;
    face_filter.last_good=now;
    face_filter.misses=0;
    r->box=b;
    r->appearance=luma_pattern(frame,FRAME_WIDTH,FRAME_HEIGHT,b.x+.5f*b.width,b.y+.5f*b.height,b.width,b.height);
    r->detail=luma_pattern(frame,FRAME_WIDTH,FRAME_HEIGHT,b.x+.5f*b.width,b.y+.35f*b.height,.68f*b.width,.48f*b.height);
}
static bool bridge_face(const uint8_t *frame,uint64_t now,struct native_box *b)
{
    const struct face_template *r=&face_filter.recent;
    if (face_filter.count!=1 || face_filter.streak<3 || !face_filter.last_good ||
        now<=face_filter.last_good || now-face_filter.last_good>120000000 ||
        face_filter.misses>=3 || r->box.width<32 || r->box.height<32) return false;
    ++face_filter.misses;
    int x,y,ix,iy;
    if (luma_align(&r->appearance,frame,0,0,6,&x,&y)<.80f) return false;
    int dx=x-r->appearance.x,dy=y-r->appearance.y;
    if (abs(dx)>6 || abs(dy)>6 ||
        luma_align(&r->detail,frame,dx,dy,3,&ix,&iy)<.82f ||
        abs(ix-r->detail.x-dx)>2 || abs(iy-r->detail.y-dy)>2) return false;
    *b=r->box;
    b->x+=dx; b->y+=dy;
    return eye_box_in_frame(as_eye_box(*b),FRAME_WIDTH,FRAME_HEIGHT);
}
#include "face-roll.h"

static void prepare_face_frame(const uint8_t *frame)
{
    face_filter.bridging=false;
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
    if (face_filter.count==1 && face_filter.roll.active &&
        follow_roll(frame,&face_filter.entries[0],&tracked[0])) {
        carried=1;
    } else {
        const bool was_rotating=face_filter.roll.active;
        face_filter.roll.active=false;
        for (unsigned i = 0; i < face_filter.count; ++i)
            if (carry_face(frame, &face_filter.entries[i], &tracked[carried],
                i==0 && !was_rotating && !face_filter.lost_previous &&
                now>=face_filter.cooldown_until && face_filter.last_search_cost<=35000000))
                ++carried;
        if (!carried && face_filter.count==1 && !was_rotating &&
            follow_roll(frame,&face_filter.entries[0],&tracked[0]))
            carried=1;
    }
    const bool light = nxl_movie!=1 && face_filter.last_search_cost>0 &&
        face_filter.last_search_cost<=28000000 && now>=face_filter.cooldown_until;
    /* Give one local retry priority after two unsupported callbacks.
     * Do not advance the search on a single dropped tracking sample. */
    const bool reacquire = light && (face_filter.turn==portrait_upright || nxl_direction()==(int)face_filter.turn) &&
        face_filter.fast_used>=SEARCH_FAST_LIMIT && !carried && face_filter.count==1 &&
        face_filter.lost_previous && !face_filter.local_lost &&
        now>=face_filter.last_search_end && now-face_filter.last_search_end>=36000000;
    int hint=nxl_direction();
    const bool shifted=hint>=0 && !carried && !face_filter.count && light &&
        face_filter.cursor.hint_code!=(unsigned)hint+1 && now>=face_filter.last_search_end+24000000;
    const bool due = now >= face_filter.next_search || reacquire || shifted;
    if (face_filter.roll.active && carried) {
        face_filter.streak=0;
        face_filter.lost_previous=false;
        if (due) verify_roll(frame,now,tracked[0]);
        scope.boxes[0]=tracked[0];
        scope.box_count=1;
        return;
    }
    const uint64_t deadline = face_filter.next_search;
    /* A spare callback can preview the next window without moving the deadline
     * on a miss. Two lost callbacks debounce a tracked face. */
    const bool advance = nxl_movie!=1 && !due && !carried && now>=face_filter.cooldown_until && face_filter.fast_used < SEARCH_FAST_LIMIT &&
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
        if (reacquire) targeted=true;
        struct eye_box anchor={0};
        enum portrait_turn predicted=face_filter.turn;
        const bool rolled=!carried && face_filter.count==1 &&
            rotated_anchor(frame,&face_filter.entries[0],face_filter.turn,&anchor,&predicted);
        /* After a missed verification with live optical support, reuse the
         * last successful scale/phase at the next scheduled opportunity.
         * Never postpone expiry or submit a box without a current match. */
        const bool retry = carried == 1 && face_filter.count == 1 &&
            face_filter.retry_confirmed && !advance &&
            /* Restrict retries to a slow, compact target. Larger foreground
             * boxes need verification at another scale, not the same view. */
            abs(face_filter.entries[0].dx) <= 6 && abs(face_filter.entries[0].dy) <= 6 &&
            tracked[0].width <= 80 && tracked[0].height <= 80;
        const bool settled=face_filter.roll.settled && carried==1 && face_filter.count==1 &&
            abs(face_filter.entries[0].dx)<=2 && abs(face_filter.entries[0].dy)<=2;
        if (settled) {
            targeted=true;
            anchor=as_eye_box(tracked[0]);
            search=(struct oriented_view){face_filter.confirmed_view,face_filter.turn};
        } else if (retry) {
            anchor = as_eye_box(tracked[0]);
            const struct portrait_view v = face_filter.confirmed_view;
            const bool inside = anchor.x >= v.left && anchor.y >= v.top &&
                anchor.x + anchor.w <= v.left + v.width &&
                anchor.y + anchor.h <= v.top + v.height;
            targeted = true;
            search = (struct oriented_view){
                inside ? v : turn_recovery_view(anchor,face_filter.turn), face_filter.turn};
        } else if (rolled) {
            targeted=true;
            search=(struct oriented_view){turn_recovery_view(anchor,predicted),predicted};
        } else if (targeted) {
            anchor=as_eye_box(carried ? tracked[0] : face_filter.entries[0].box);
            search=(struct oriented_view){turn_recovery_view(anchor,face_filter.turn),face_filter.turn};
        } else {
            search=next_discovery(carried!=0);
        }
        start_search(targeted?2:1,search.view,search.turn,advance);
        const unsigned found = portrait_search_checked(model,frame,&search.view,boxes,search.turn);
        stop_search(found,boxes);
        const bool strict_search = advance || (!face_filter.count && saved.discovery_attempts >= 4 && saved.discovery_attempts < 18);
        unsigned kept = 0;
        for (unsigned i=0; i<found; ++i) {
            /* Reject marginal previews and early fallback hits. Later regular
             * searches restore sensitivity. Confidence is the fixed-point product of two heads. */
            const uint32_t limit=hint==(int)search.turn && !face_filter.count && !targeted ?
                UINT32_C(1299191230) : UINT32_C(1546141041);
            if (!strict_search || boxes[i].score >= limit)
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
        /* Count an empty early view only in the initial sweep, after two
         * inexpensive samples. Replay marginal hits at the regular threshold. */
        const bool empty_preview = advance && !face_filter.count && !found &&
            saved.discovery_attempts < 4 && face_filter.last_search_cost > 0 &&
            face_filter.last_search_cost <= 35000000 && elapsed > 0 && elapsed <= 35000000;
        face_filter.last_search_cost = elapsed;
        if (elapsed>=40000000) face_filter.cooldown_until=done+350000000;
        /* Budget at most one inference per callback and back off under load. */
        if (advance && !scope.fresh) {
            if (!empty_preview) face_filter.cursor = saved;
            face_filter.local_lost = was_local_lost;
        } else {
            uint64_t interval = (scope.fresh || carried) ? SEARCH_LOCKED_NS : SEARCH_IDLE_NS;
            if (nxl_movie!=1 && elapsed && elapsed<=28000000 && now>=face_filter.cooldown_until) {
                if (!scope.fresh && !carried && !face_filter.count) {
                    interval = elapsed<=18000000 ? (hint>=0 && face_filter.cursor.discovery_attempts<8 ? 24000000 : 34000000) : 55000000;
                    if (face_filter.cursor.discovery_attempts>=32 && interval<50000000)
                        interval=50000000;
                } else if (carried>1) {
                    interval=105000000;
                }
            }
            const uint64_t scheduled = advance ? deadline : now;
            face_filter.next_search = scheduled + interval + (elapsed < 120000000 ? elapsed : 120000000);
        }
        if (!advance)
            face_filter.retry_confirmed = !scope.fresh && !retry && carried == 1 &&
                                          face_filter.count == 1;
        if (scope.fresh) {
            face_filter.roll.settled=settled;
            face_filter.retry_confirmed = false;
            face_filter.confirmed_view = search.view;
            remember_faces(frame, now,search.turn);
            if (scope.box_count==1) recent_face(frame,scope.boxes[0],now);
            else face_filter.streak=0;
            portrait_face_trace[TRACE_TURN]=search.turn;
            return;
        }
    }
    if (carried==1 && face_filter.count==1) recent_face(frame,tracked[0],now);
    else if (!carried && bridge_face(frame,now,&tracked[0])) {
        carried=1;
        face_filter.bridging=true;
    } else face_filter.streak=0;
    memcpy(scope.boxes, tracked, carried * sizeof(tracked[0]));
    scope.box_count = carried;
}
