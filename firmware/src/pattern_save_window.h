/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FM1_PATTERN_SAVE_WINDOW_H
#define FM1_PATTERN_SAVE_WINDOW_H
#include <stdint.h>

/* A pure admission policy. These experimental bounds assume a RAM scanner
 * stays live throughout the hold. No device adapter or flash command lives
 * here. The caller must independently qualify the operation and the worker,
 * verify readability before release and supply coherent clock snapshots.
 * All absolute times are wrapping 24 MHz ticks. Timer5 age uses 6 MHz ticks. */
enum {
    SW_US = 24, SW_PERIOD = 5500 * SW_US, SW_AUDIO = SW_PERIOD - 100 * SW_US,
    SW_POLL_GUARD = 10 * SW_US, SW_TICK = 100 * SW_US, SW_SCANS = 4 * 10 * SW_US,
    SW_CHECK = 15 * SW_US, SW_PARK = 18 * SW_US, SW_RESUME = 12 * SW_US,
    SW_RELEASE = 2 * SW_US, SW_DISPATCH = 2 * SW_US, SW_PUBLISH = SW_US,
    SW_CAP = 400 * SW_US, SW_MAX_SKIPS = 8
};

typedef struct {
    uint32_t now, edge, sequence, current_sequence, poll;
    uint16_t timer_age;
    uint8_t phase; /* 0 immediately after a regular poll, 1..4 for an extra poll */
    uint8_t blocked; /* busy audio, worker, debt, missed scan, clock or lease fault */
} fm1_save_sample;
enum fm1_save_stage {
    SW_WAIT, SW_OFFER, SW_PARKING, SW_OWNED, SW_RESUMING, SW_RETIRED, SW_DEFER, SW_FAULT
};
enum fm1_save_event { SW_REQUEST, SW_PARKED, SW_TOUCH, SW_RESUME_BEGIN, SW_READY, SW_FINISH };
typedef struct {
    uint32_t sequence, edge, poll, last, since, poll_limit, planned;
    uint16_t age;
    uint8_t phase;
    uint8_t stage, seen, used, skips;
} fm1_save_window;

static inline int fm1_save_forward(uint32_t now, uint32_t then)
{
    return now != then && now - then < UINT32_C(0x80000000);
}

static inline int fm1_save_room(const fm1_save_window *w, uint32_t now, uint32_t need)
{
    uint32_t audio = now - w->edge, poll = now - w->poll;
    return audio < SW_AUDIO && need < SW_AUDIO - audio &&
           poll < w->poll_limit && need < w->poll_limit - poll;
}

/* A refusal leaves a later poll of this same half available. Once a park
 * is attempted that half is consumed. Count starvation by halves, never by
 * foreground calls. On expiry the caller must fall back to STOP or contain
 * an already-started transaction. Never discard a paused operation. */
static inline enum fm1_save_stage fm1_save_offer(fm1_save_window *w,
                                                const fm1_save_sample *s, uint32_t cost_us)
{
    if (w->stage != SW_WAIT) return SW_FAULT;
    if (s->sequence != s->current_sequence) return SW_WAIT;
    if (w->seen) {
        if (!fm1_save_forward(s->poll, w->poll)) return SW_WAIT;
        if (s->sequence == w->sequence) {
            if (s->edge != w->edge || w->used) return SW_WAIT;
        } else {
            if (!fm1_save_forward(s->sequence, w->sequence) ||
                !fm1_save_forward(s->edge, w->edge)) return SW_WAIT;
            uint32_t skipped = s->sequence - w->sequence - w->used;
            if (skipped >= (uint32_t)SW_MAX_SKIPS - w->skips)
                return w->stage = SW_DEFER;
            if (s->edge - w->edge < (s->sequence - w->sequence) * SW_PERIOD)
                return w->stage = SW_DEFER;
            w->skips += (uint8_t)skipped;
            w->used = 0;
        }
    }
    w->seen = 1;
    w->sequence = s->sequence;
    w->edge = s->edge;
    w->poll = s->poll;
    if (!cost_us || cost_us >= SW_CAP / SW_US || s->blocked ||
        s->phase >= 5 || s->timer_age >= SW_TICK / 4 ||
        s->poll - s->edge >= SW_AUDIO || !fm1_save_forward(s->now, s->poll))
        return SW_WAIT;
    uint32_t span = (5u - s->phase) * SW_TICK - 4u * s->timer_age;
    if (span <= SW_POLL_GUARD) return SW_WAIT;
    w->poll_limit = span - SW_POLL_GUARD;
    w->planned = cost_us * SW_US + SW_SCANS + SW_CHECK;
    if (w->planned >= SW_CAP ||
        !fm1_save_room(w, s->now, SW_DISPATCH + SW_PARK + SW_PUBLISH + w->planned + SW_RESUME + SW_RELEASE))
        return SW_WAIT;
    w->last = w->since = s->now;
    w->age = s->timer_age;
    w->phase = s->phase;
    w->skips = 0;
    w->used = 1;
    return w->stage = SW_OFFER;
}

/* Check around every external operation, including resume and release.
 * No transition from a fault is defined. All deadline ties are failures. */
static inline int fm1_save_transition(fm1_save_window *w, const fm1_save_sample *s,
                                      enum fm1_save_event event)
{
    uint32_t dt = s->now - w->since;
    if (s->blocked || s->sequence != w->sequence || s->current_sequence != w->sequence ||
        s->edge != w->edge || s->poll != w->poll || s->timer_age != w->age ||
        s->phase != w->phase || s->now - w->last >= SW_PERIOD)
        goto fail;
    w->last = s->now;
    switch (event) {
    case SW_REQUEST:
        if (w->stage != SW_OFFER || dt >= SW_DISPATCH ||
            !fm1_save_room(w, s->now, SW_PARK + SW_PUBLISH + w->planned + SW_RESUME + SW_RELEASE)) goto fail;
        w->stage = SW_PARKING;
        break;
    case SW_PARKED:
        if (w->stage != SW_PARKING || !dt || dt >= SW_PARK ||
            !fm1_save_room(w, s->now, SW_PUBLISH + w->planned + SW_RESUME + SW_RELEASE)) goto fail;
        w->stage = SW_OWNED;
        break;
    case SW_TOUCH:
    case SW_RESUME_BEGIN:
        if (w->stage != SW_OWNED || dt >= w->planned + SW_PUBLISH ||
            !fm1_save_room(w, s->now, SW_RESUME + SW_RELEASE)) goto fail;
        if (event == SW_TOUCH) return 1;
        if (!dt) goto fail;
        w->stage = SW_RESUMING;
        break;
    case SW_READY:
        if (w->stage != SW_RESUMING || !dt || dt >= SW_RESUME ||
            !fm1_save_room(w, s->now, SW_RELEASE)) goto fail;
        w->stage = SW_RETIRED;
        break;
    case SW_FINISH:
        if (w->stage != SW_RETIRED || dt >= SW_RELEASE ||
            !fm1_save_room(w, s->now, 0)) goto fail;
        w->stage = SW_WAIT;
        break;
    default:
        goto fail;
    }
    w->since = s->now;
    return 1;
fail:
    w->stage = SW_FAULT;
    return 0;
}

/* Reprice the remaining work immediately before a read, write-enable,
 * issue, resume or progress quantum. A slow takeover must never turn an
 * originally valid poll into permission to start a late command. */
static inline int fm1_save_reserve(fm1_save_window *w, uint32_t remaining_us)
{
    if (w->stage != SW_OWNED || remaining_us >= SW_CAP / SW_US ||
        w->last - w->since + remaining_us * SW_US + SW_SCANS + SW_CHECK >= w->planned + SW_PUBLISH) {
        w->stage = SW_FAULT;
        return 0;
    }
    return 1;
}
#endif
