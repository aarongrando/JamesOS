/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SMK37_WHEEL_LOGIC_H
#define SMK37_WHEEL_LOGIC_H
#include <stdint.h>
/* The SMK-37 wheels, from readings to bend and amount: pure logic (host-tested by tests/test_smk37_wheel_logic.c).
 * A wheel's travel is much narrower than the ADC range and differs from keyboard to keyboard, so its end stops are
 * learned from the readings (0..1023, one every SMK_WHEEL_POLL_MS from smk37_panel.c).
 *
 * A stop moves outward only to a reading that stayed beyond it for SMK_WHEEL_HOLD polls in a row. It used to move to
 * any single reading, for good: the mod wheel rests on its high stop, so one reading above the true rest left the
 * wheel reading raised, and the master filter partly closed (WHEEL = FILTER), until the power went off. */
#define SMK_WHEEL_POLL_MS 8u
#define SMK_WHEEL_DEAD 12            /* counts next to the centre or the rest stop that read as that position */
#define SMK_WHEEL_HOLD 32u           /* polls (a quarter second) a reading stays beyond a stop before the stop moves */
/* The mod wheel's rest stop also comes back: while the wheel sits steady just under it (more than REST_MARGIN and at
 * most REST_ZONE counts), the stop follows the wheel down one count every REST_POLLS polls (2 s). A rest that sinks
 * after power-on, or a stop learned too high, is zero again within a minute. The price: a wheel left raised by no more
 * than (REST_ZONE - DEAD) counts, about an eighth of its travel (amount 17), fades to zero at that rate, in 40 s at most.
 * Beyond the zone nothing moves. */
#define SMK_WHEEL_REST_MARGIN 4
#define SMK_WHEEL_REST_ZONE 32
#define SMK_WHEEL_REST_POLLS 250u
#define SMK_WHEEL_MIN_SPAN 64        /* the rest stop never comes closer to the far stop than this */

typedef struct {
    int16_t at;      /* the stop, in counts */
    int16_t edge;    /* the least extreme reading of the run beyond it */
    uint8_t run;     /* polls in a row beyond it */
} smk_stop_t;

/* dir: +1 for a high stop, -1 for a low one. */
static inline void smk_stop_learn(smk_stop_t *s, int32_t reading, int32_t dir)
{
    if ((reading - s->at) * dir <= 0) { s->run = 0u; return; }
    if (!s->run || (reading - s->edge) * dir < 0) s->edge = (int16_t)reading;
    if (++s->run >= SMK_WHEEL_HOLD) { s->at = s->edge; s->run = 0u; }
}

/* The mod wheel: rest on the high stop (amount 0), fully up on the low stop (127). */
typedef struct { smk_stop_t low, high; uint8_t rest; } smk_mod_wheel_t;
#define SMK_MOD_WHEEL_INIT {{474, 0, 0u}, {629, 0, 0u}, 0u}

static inline uint32_t smk_mod_wheel_step(smk_mod_wheel_t *w, int32_t reading)
{
    int32_t under, amount;
    smk_stop_learn(&w->low, reading, -1);
    smk_stop_learn(&w->high, reading, 1);
    under = w->high.at - reading;
    if (under > SMK_WHEEL_REST_MARGIN && under <= SMK_WHEEL_REST_ZONE &&
        w->high.at - w->low.at > SMK_WHEEL_MIN_SPAN) {
        if (++w->rest >= SMK_WHEEL_REST_POLLS) { w->rest = 0u; --w->high.at; }
    } else w->rest = 0u;
    amount = (w->high.at - reading - SMK_WHEEL_DEAD) * 127 / (w->high.at - w->low.at - SMK_WHEEL_DEAD);
    return (uint32_t)(amount < 0 ? 0 : amount > 127 ? 127 : amount);
}

/* The pitch wheel: sprung to a centre that is learned from the first reading, a dead band around it, and a stop on
 * each side that starts 80 counts out. Returns the bend, -8192..8191. */
typedef struct { int16_t center; smk_stop_t low, high; } smk_pitch_wheel_t;

static inline int32_t smk_pitch_wheel_step(smk_pitch_wheel_t *w, int32_t reading)
{
    int32_t delta, bend;
    if (!w->center) {
        w->center = (int16_t)reading;
        w->low.at = (int16_t)(reading - 80); w->high.at = (int16_t)(reading + 80);
        w->low.run = w->high.run = 0u;
    }
    smk_stop_learn(&w->low, reading, -1);
    smk_stop_learn(&w->high, reading, 1);
    delta = reading - w->center;
    bend = delta > SMK_WHEEL_DEAD ? (delta - SMK_WHEEL_DEAD) * 8191 / (w->high.at - w->center - SMK_WHEEL_DEAD) :
           delta < -SMK_WHEEL_DEAD ? (delta + SMK_WHEEL_DEAD) * 8192 / (w->center - w->low.at - SMK_WHEEL_DEAD) : 0;
    return bend > 8191 ? 8191 : bend < -8192 ? -8192 : bend;   /* a reading beyond a stop that has not moved yet */
}
#endif
