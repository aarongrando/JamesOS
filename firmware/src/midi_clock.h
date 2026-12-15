#ifndef FM1_MIDI_CLOCK_H
#define FM1_MIDI_CLOCK_H

/* Audio-owned MIDI clock follower. All timestamps are monotonically increasing
 * audio frames in the same epoch, including time spent stopped. Input events
 * must be delivered in timestamp order. No allocation or platform calls.
 *
 * Timing limitation: an observed long acquisition gap that could be either
 * jitter or a missed clock is refused rather than assigned an invented pulse.
 * A missed clock whose arrival gap overlaps ordinary jitter cannot always be
 * detected at all; in that case this follower may retain a phase error. The
 * source must provide sufficiently reliable F8 delivery for phase alignment.
 * ±3 ms seeded host jitter is covered; this is not a measured device limit.
 *
 * Pulses with the same frame: a host that held pulses back delivers them
 * together (one USB packet has one receipt time). Each is a pulse and is
 * counted; none but the first has an interval, so they tell nothing about
 * tempo, and a long gap before them was the wait, not a missing pulse.
 * Until the follower has locked since its window began from nothing (start-up,
 * a lost clock, a failure), a clock in which no pulse after the first came
 * alone is refused (INVALID) when that window closes, 24 pulses in. Pulses that
 * come within 1.5 ms of the one before count as together here (a clock sent
 * twice reaches the TRS input, polled at 2 kHz, one poll apart about two times
 * in three); single pulses at 300 BPM with 3 ms of jitter are 2.3 ms apart or
 * more. A clock sent twice or three times is that, jitter or not. So is a host
 * whose every pulse in that first window came with another, which cannot be
 * told from it. */
#include <stdint.h>
#include <string.h>
#include "midi_clock_math.h"
/* BR_COLD_SIZE: see instrument_audio.c; empty when this header is used on its own. */
#ifndef BR_COLD_SIZE
#define BR_COLD_SIZE
#endif

#define FM1_MC_START    1u
#define FM1_MC_CONTINUE 2u
#define FM1_MC_STOP     4u
#define FM1_MC_LOCKED   8u
#define FM1_MC_LOST    16u
#define FM1_MC_INVALID 32u
#define FM1_MC_SUSPECT 64u
#define FM1_MC_REJECTED 128u
#define FM1_MC_GROUP_FRAMES(rate) ((rate) * 3u / 2000u) /* 1.5 ms */

typedef struct {
    uint64_t now, last_tick, wait_since, phase_q16, period_q16, phase_remainder;
    uint64_t probe_tick, probe_period_q16;
    uint64_t window_start, window_last, window_candidate_q16, acquisition_origin_q16;
    uint64_t acquisition_start_frame;
    /* acquisition_max_gap: the longest wait for one pulse so far; acquisition_gap: the last
     * pulse's wait, entered once it is known how many pulses came with it. */
    uint32_t acquisition_max_gap, acquisition_gap;
    uint32_t acquisition_ticks, acquisition_raw_intervals;
    uint32_t sample_rate, min_period, max_period;
    int32_t phase_adjust_q16;
    uint8_t have_tick, intervals, locked, lost, running, pending, multiple_run;
    uint8_t probe_active, probe_intervals, window_have, window_intervals, window_ticks, window_good;
    /* For pulses delivered together (see the top of this file):
     * window_owed: the pulses the last long gap was taken to stand for, which may still
     *   arrive with it;
     * acquisition_group: the pulses that came with the last one (low 7 bits), and bit 7
     *   once any did since acquisition began;
     * counted: 0, or 1 + n when the phase was set at the last pulse's frame from a count
     *   that already holds n pulses still to arrive with it;
     * window_packet: the pulses that came together (within 1.5 ms) up to the last one so far,
     *   at most 255;
     * window_lone, since the window began from nothing: bit 0 once a pulse other than the
     *   first came alone, bit 1 while the first pulse's group is the last one, bit 2 once the
     *   follower has locked (the sent-twice check is off). */
    uint8_t window_owed, acquisition_group, counted, window_packet, window_lone;
} fm1_midi_clock_t;

/* The pulses a gap stands for at the period: the nearest whole number, 1..most. Locked, a
 * gap can be as long as the loss timeout of fm1_mc_advance, 100 ms, which is 12 periods at
 * 300 BPM; while acquiring the period is provisional and a gap stands for 4 at most. The
 * window and the interval take the same count, so the pulses delivered with a gap's last
 * one (window_owed) are the ones its wait explains, and no more. */
#define FM1_MC_LOCKED_GAP_PULSES 12u
static uint32_t fm1_mc_gap_pulses(uint64_t span_q16, uint64_t period_q16, uint32_t most)
{
    uint64_t rounded = span_q16 + (period_q16 >> 1), next = 2u * period_q16;
    uint32_t n = 1u;
    while (n < most && rounded >= next) { ++n; next += period_q16; }
    return n;
}

/* The last pulse's wait, shared among the pulses that came with it, joins the longest. */
static void fm1_mc_gap_enter(fm1_midi_clock_t *c)
{
    uint32_t each = c->acquisition_gap / (1u + (c->acquisition_group & 127u));
    if (each > c->acquisition_max_gap) c->acquisition_max_gap = each;
}

/* The accepted range is 30..300 BPM, at 24 pulses per quarter, with a
 * two-frame interval margin for timestamp quantization and boundary jitter. */
BR_COLD_SIZE static void fm1_mc_init(fm1_midi_clock_t *c, uint32_t sample_rate)
{
    memset(c, 0, sizeof *c);
    c->sample_rate = sample_rate;
    c->min_period = sample_rate / 120u; /* 300 BPM */
    c->max_period = (sample_rate + 11u) / 12u;  /* 30 BPM */
    c->min_period = c->min_period > 2u ? c->min_period - 2u : 1u;
    c->max_period += 2u;
    if (c->max_period < c->min_period) c->max_period = c->min_period;
}

/* Advances running musical phase in 1/65536 MIDI-clock pulses. Continue
 * advancing at the last estimate after loss: the owner decides whether to
 * stop/freeze. A single call must span no more than 0x00ffffff frames. */
BR_COLD_SIZE static uint32_t fm1_mc_advance(fm1_midi_clock_t *c, uint64_t frame)
{
    uint64_t delta, timeout, advance, limit;
    int64_t adjustment;
    uint32_t result = 0u;
    if (frame < c->now || frame - c->now > 0x00ffffffu) return FM1_MC_INVALID;
    delta = frame - c->now;
    /* Acquisition has no trusted rate. Keep phase frozen until the
     * validated raw-clock count can advance it, without a backward snap. */
    if (c->running && c->locked && c->period_q16) {
        uint64_t numerator = (delta << 32) + c->phase_remainder;
        advance = fm1_clock_div64(numerator, c->period_q16, &c->phase_remainder);
        limit = advance / 8u;
        adjustment = c->phase_adjust_q16;
        if (adjustment > (int64_t)limit) adjustment = (int64_t)limit;
        if (adjustment < -(int64_t)limit) adjustment = -(int64_t)limit;
        c->phase_q16 += (uint64_t)((int64_t)advance + adjustment);
        c->phase_adjust_q16 -= (int32_t)adjustment;
    }
    c->now = frame;
    if (c->have_tick || c->pending) {
        /* Four predicted clock intervals, with 100 ms minimum, avoids a
         * single late pulse falsely declaring loss at high tempos. */
        /* An unlocked estimate can be far from the source tempo. Use the
         * slowest supported clock for acquisition/loss detection. */
        timeout = c->locked && c->period_q16 ? (4u * c->period_q16 + 65535u) >> 16 :
                                               4u * (uint64_t)c->max_period;
        if (timeout < c->sample_rate / 10u) timeout = c->sample_rate / 10u;
        if (frame - (c->have_tick ? c->last_tick : c->wait_since) > timeout) {
            c->have_tick = c->intervals = c->locked = 0u;
            c->probe_active = c->probe_intervals = 0u;
            c->window_have = c->window_intervals = c->window_ticks = c->window_good = 0u;
            if (!c->lost) { c->lost = 1u; result |= FM1_MC_LOST; }
        }
    }
    return result;
}

/* Returns action flags. START/CONTINUE become effective on the next F8;
 * STOP is immediate. Reordered timestamps must be rejected upstream;
 * simultaneous ordered events are allowed, F8s among them (see above). */
BR_COLD_SIZE static uint32_t fm1_mc_event(fm1_midi_clock_t *c, uint8_t status, uint64_t frame)
{
    uint32_t result = fm1_mc_advance(c, frame);
    uint64_t elapsed, candidate, multiples, estimate, raw_elapsed = 0u;
    int32_t error, correction;
    uint32_t same = 0u, more = 0u;
    if (result & FM1_MC_INVALID) return result;
    if (status == 0xFAu || status == 0xFBu) {
        if (c->running) result |= FM1_MC_STOP;
        c->running = 0u;
        c->probe_active = c->probe_intervals = 0u;
        c->pending = status;
        c->wait_since = frame;
        return result;
    }
    if (status == 0xFCu) {
        c->running = 0u; c->pending = 0u;
        c->probe_active = c->probe_intervals = 0u;
        return result | FM1_MC_STOP;
    }
    if (status != 0xF8u) return result | FM1_MC_INVALID;
    /* Estimate tempo from a whole beat of received pulses. Independent
     * arrival jitter then affects only the two window endpoints, rather
     * than biasing an EMA toward long individually accepted intervals.
     * Every ordered F8 contributes, even when its individual interval is
     * too noisy for phase tracking. */
    if (!c->window_have) {
        c->window_have = 1u; c->window_start = c->window_last = frame;
        c->window_intervals = c->window_ticks = 0u;
        c->window_owed = 0u;
        c->window_packet = 1u; c->window_lone = 2u;
    } else {
        uint64_t window_period;
        uint32_t elapsed_ticks = 1u;
        if (frame < c->window_last) return result | FM1_MC_INVALID;
        same = frame == c->window_last;
        raw_elapsed = frame - c->window_last;
        c->window_last = frame;
        if (raw_elapsed <= FM1_MC_GROUP_FRAMES((uint64_t)c->sample_rate)) {
            if (c->window_packet < 255u) ++c->window_packet;
        } else {
            if (c->window_packet == 1u && !(c->window_lone & 2u)) c->window_lone |= 1u;
            c->window_lone &= (uint8_t)~2u; c->window_packet = 1u;
        }
        if (same) {
            /* Delivered with the pulse before it. If that pulse's gap was
             * taken to stand for missed clocks, this is one of them. */
            if (c->window_owed) { --c->window_owed; elapsed_ticks = 0u; }
            more = c->counted;
        } else {
            c->counted = 0u;
            c->window_owed = 0u;
            /* A clearly long gap can stand for missed clocks. A 7/4 threshold
             * avoids mistaking the supported ±3 ms jitter at 300 BPM for a
             * missing pulse; ambiguous gaps remain one observation. */
            if (c->intervals >= 3u && c->period_q16 &&
                (raw_elapsed << 16) >= c->period_q16 * 7u / 4u) {
                elapsed_ticks = fm1_mc_gap_pulses(raw_elapsed << 16, c->period_q16,
                                                  c->locked ? FM1_MC_LOCKED_GAP_PULSES : 4u);
                c->window_owed = (uint8_t)(elapsed_ticks - 1u);
            }
        }
        if (!c->locked && c->running) {
            if (same) {
                if ((c->acquisition_group & 127u) < 127u) ++c->acquisition_group;
                c->acquisition_group |= 128u;
            } else {
                fm1_mc_gap_enter(c);
                c->acquisition_gap = raw_elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)raw_elapsed;
                c->acquisition_group &= 128u;
            }
            if (c->acquisition_raw_intervals == UINT32_MAX)
                return result | FM1_MC_INVALID;
            ++c->acquisition_raw_intervals;
        }
        c->window_ticks = (uint8_t)(c->window_ticks + elapsed_ticks);
        /* 24 intervals, or fewer once the window spans more than 243 periods (each interval
         * can stand for FM1_MC_LOCKED_GAP_PULSES), so its count cannot wrap. */
        if (++c->window_intervals == 24u || c->window_ticks > 255u - FM1_MC_LOCKED_GAP_PULSES) {
            /* window_ticks is never 0 here: an interval adds none only after one that added two or more. */
            window_period = fm1_clock_div64((frame - c->window_start) << 16, c->window_ticks ? c->window_ticks : 1u, 0);
            /* Not locked since the window began from nothing, and no pulse after the first came
             * alone: a clock sent twice or three times, or a host that cannot be told from one
             * (see the top of this file). Refuse it rather than follow two or three times its
             * tempo. Only the first window after start-up, a lost clock or a refusal can get
             * here: the lock comes no sooner than its close. */
            if (!c->locked && !(c->window_lone & 5u)) {
                c->window_have = 0u; c->window_good = 0u;
                return result | FM1_MC_INVALID;
            }
            if (window_period >= (uint64_t)(c->min_period - c->min_period / 25u) * 65536u &&
                window_period <= (uint64_t)(c->max_period + c->max_period / 25u) * 65536u) {
                /* Endpoints can move a little outside the supported range
                 * due to arrival jitter; clamp only the window estimate. */
                if (window_period < ((uint64_t)c->min_period << 16))
                    window_period = (uint64_t)c->min_period << 16;
                if (window_period > ((uint64_t)c->max_period << 16))
                    window_period = (uint64_t)c->max_period << 16;
                if (!c->locked) {
                    if (c->window_good &&
                        window_period >= c->window_candidate_q16 * 7u / 8u &&
                        window_period <= c->window_candidate_q16 * 9u / 8u) {
                        c->period_q16 = (c->window_candidate_q16 + window_period) / 2u;
                        c->phase_remainder = 0u;
                        if (c->running) {
                            /* Count observed edges directly. A long gap may
                             * indicate a missing pulse or excessive arrival
                             * jitter; do not silently guess in the overlap. */
                            c->acquisition_ticks = c->acquisition_raw_intervals;
                            /* This pulse's own wait is a long gap like any other,
                             * unless pulses have been coming together: then the rest
                             * of its group may be about to arrive, and they are
                             * counted as they do. */
                            if (!(c->acquisition_group & 128u)) fm1_mc_gap_enter(c);
                            if (((uint64_t)c->acquisition_max_gap << 16) >= c->period_q16 * 7u / 4u) {
                                uint64_t period_frames = (c->period_q16 + 65535u) >> 16;
                                uint64_t jitter_span = (uint64_t)c->sample_rate * 8u / 1000u + 2u;
                                uint64_t inferred;
                                if (c->acquisition_max_gap <=
                                    period_frames + jitter_span + period_frames / 16u)
                                    return result | FM1_MC_INVALID;
                                inferred = fm1_clock_div64(
                                    ((frame - c->acquisition_start_frame) << 16) + c->period_q16 / 2u,
                                    c->period_q16, 0);
                                if (inferred <= c->acquisition_raw_intervals ||
                                    inferred - c->acquisition_raw_intervals > 4u || inferred > UINT32_MAX)
                                    return result | FM1_MC_INVALID;
                                c->acquisition_ticks = (uint32_t)inferred;
                            }
                            c->phase_q16 = c->acquisition_origin_q16 + ((uint64_t)c->acquisition_ticks << 16);
                            /* The count holds this pulse, and the ones a timed count
                             * found missing: if they arrive with it they are not new. */
                            c->counted = (uint8_t)(1u + c->acquisition_ticks - c->acquisition_raw_intervals);
                            more = 0u;
                        }
                        /* The window's period is trusted now, also when every single
                         * interval was out of range (a host that always holds pulses
                         * back, at a slow tempo). */
                        if (!c->intervals) c->intervals = 1u;
                        c->phase_adjust_q16 = 0;
                        c->locked = 1u; c->lost = 0u; result |= FM1_MC_LOCKED;
                        c->window_good = 0u; c->window_lone |= 4u;
                    } else {
                        c->window_candidate_q16 = window_period;
                        c->window_good = 1u;
                    }
                } else if (c->period_q16 &&
                           window_period >= c->period_q16 * 3u / 4u &&
                           window_period <= c->period_q16 * 5u / 4u) {
                    c->period_q16 = (3u * c->period_q16 + window_period) / 4u;
                    c->phase_remainder = 0u;
                }
            } else if (!c->locked) c->window_good = 0u;
            c->window_start = frame; c->window_intervals = c->window_ticks = 0u;
        }
    }
    /* Transport starts on the first subsequent ordered F8 even if that
     * interval is too noisy for tempo estimation. The audio owner can
     * follow the raw pulse count while the tempo is being verified. */
    if (c->pending) {
        if (c->pending == 0xFAu) {
            c->phase_q16 = 0u; c->phase_remainder = 0u;
            c->phase_adjust_q16 = 0; result |= FM1_MC_START;
        } else result |= FM1_MC_CONTINUE;
        c->pending = 0u; c->running = 1u;
        c->last_tick = frame; c->have_tick = 1u;
        c->counted = 1u;
        if (!c->locked) {
            c->acquisition_origin_q16 = c->phase_q16;
            c->acquisition_ticks = c->acquisition_raw_intervals = 0u;
            c->acquisition_start_frame = frame; c->acquisition_max_gap = 0u;
            c->acquisition_gap = 0u; c->acquisition_group = 0u;
        }
        return result;
    }
    if (same) {
        /* No interval to measure: the tempo, the probe and the phase slew stay
         * as they are. Once the pulses that came together account for the gap
         * before them, it was their wait and not a slower clock. Where the
         * phase was just set by counting pulses (START, CONTINUE, lock), this
         * pulse is one more, unless that count already holds it; otherwise the
         * running phase has already passed it. Before lock it was counted above. */
        if (!c->window_owed) c->multiple_run = 0u;
        if (more > 1u) --c->counted;
        else if (more && c->running && c->locked) c->phase_q16 += 65536u;
        if (c->running && c->locked && c->period_q16) {
            /* Each pulse pulls the phase a quarter of the way to the nearest
             * pulse (below). One that came with others pulls a quarter of what
             * the ones before it left, so a host that holds pulses back steers
             * the phase as firmly as one that does not. */
            error = (int32_t)(c->phase_q16 & 65535u);
            if (error > 32768) error -= 65536;
            c->phase_adjust_q16 -= (error + c->phase_adjust_q16) / 4;
        }
        return result;
    }
    if (c->probe_active) {
        /* A run of early pulses may be a faster clock, or an extra pulse.
         * Keep the old period until three consecutive consistent intervals
         * establish the new one; the owner must hold/freeze while suspect. */
        elapsed = frame - c->probe_tick;
        if (!elapsed || elapsed > UINT32_MAX) return result | FM1_MC_INVALID;
        candidate = elapsed << 16;
        if (candidate >= ((uint64_t)c->min_period << 16) &&
            candidate <= ((uint64_t)c->max_period << 16) &&
            candidate < c->period_q16 * 3u / 4u &&
            (!c->probe_intervals ||
             (candidate >= c->probe_period_q16 * 3u / 4u &&
              candidate <= c->probe_period_q16 * 5u / 4u))) {
            c->probe_tick = frame;
            c->probe_period_q16 = c->probe_intervals ?
                (3u * c->probe_period_q16 + candidate) / 4u : candidate;
            if (++c->probe_intervals == 3u) {
                c->locked = 0u;
                c->acquisition_origin_q16 = c->phase_q16;
                c->acquisition_ticks = c->acquisition_raw_intervals = 0u; c->window_good = 0u;
                c->acquisition_start_frame = frame; c->acquisition_max_gap = 0u;
                c->acquisition_gap = 0u; c->acquisition_group = 0u;
                c->period_q16 = c->probe_period_q16;
                c->phase_remainder = 0u;
                c->last_tick = frame;
                c->have_tick = 1u;
                c->intervals = 1u;
                c->multiple_run = 0u;
                c->probe_active = c->probe_intervals = 0u;
                c->window_start = frame; c->window_intervals = c->window_ticks = 0u;
                return result | FM1_MC_SUSPECT;
            }
            return result | FM1_MC_REJECTED;
        }
        /* Probe did not persist: reconsider this pulse against the last
         * valid clock, then reacquire lock on the original tempo. */
        c->probe_active = c->probe_intervals = 0u;
    }
    if (c->have_tick) {
        elapsed = frame - c->last_tick;
        if (!elapsed || elapsed > UINT32_MAX) return result | FM1_MC_INVALID;
        candidate = elapsed << 16;
        if (c->period_q16 && c->intervals && c->locked &&
            candidate >= ((uint64_t)c->min_period << 16) &&
            candidate < c->period_q16 * 3u / 4u) {
            c->probe_tick = frame;
            c->probe_period_q16 = 0u;
            c->probe_intervals = 0u;
            c->probe_active = 1u;
            c->multiple_run = 0u;
            return result | FM1_MC_REJECTED;
        }
        multiples = 1u;
        if (c->period_q16 && c->intervals) {
            /* Round to the nearest interval, as the window does; comparisons
             * avoid a wide division for every received MIDI clock. */
            multiples = fm1_mc_gap_pulses(candidate, c->period_q16,
                                          c->locked ? FM1_MC_LOCKED_GAP_PULSES : 4u);
            if (c->locked && multiples > 1u && (raw_elapsed << 16) >= c->period_q16 * 3u / 2u &&
                candidate <= ((uint64_t)c->max_period << 16)) {
                if (c->multiple_run < 3u) ++c->multiple_run;
            } else c->multiple_run = 0u;
            if (c->multiple_run < 3u) {
                if (multiples == 2u) candidate >>= 1;
                else if (multiples == 4u) candidate >>= 2;
                else if (multiples > 1u) candidate = fm1_clock_div64(candidate, multiples, 0);
            }
        }
        if (candidate < ((uint64_t)c->min_period << 15) ||
            candidate > ((uint64_t)c->max_period << 16) * 9u / 8u ||
            (c->period_q16 && c->intervals && c->multiple_run < 3u &&
             (candidate < c->period_q16 / 2u ||
                               candidate > c->period_q16 * 3u / 2u))) {
            /* While acquiring, ordered raw clocks still prove the source is
             * present even if the provisional period is far from reality. */
            if (!c->locked) { c->last_tick = frame; c->have_tick = 1u; }
            return result | FM1_MC_REJECTED;
        }
        /* A single interval near a tempo endpoint can exceed the bounds
         * solely due to jitter. Initial acquisition uses a bounded estimate;
         * the longer window subsequently controls steady-state tempo. */
        if (!c->locked && candidate < ((uint64_t)c->min_period << 16))
            candidate = (uint64_t)c->min_period << 16;
        if (!c->locked && candidate > ((uint64_t)c->max_period << 16))
            candidate = (uint64_t)c->max_period << 16;
        estimate = c->period_q16;
        if (!estimate && c->running) c->phase_q16 += multiples * 65536u;
        c->period_q16 = estimate && c->intervals && c->multiple_run < 3u ?
                          (c->locked ? estimate : (7u * estimate + candidate) / 8u) : candidate;
        if (c->period_q16 != estimate) c->phase_remainder = 0u;
        if (c->multiple_run == 3u) {
            c->multiple_run = 0u;
            c->locked = 0u;
            c->acquisition_origin_q16 = c->phase_q16;
            c->acquisition_ticks = c->acquisition_raw_intervals = 0u; c->window_good = 0u;
            c->acquisition_start_frame = frame; c->acquisition_max_gap = 0u;
            c->acquisition_gap = 0u; c->acquisition_group = 0u;
            c->intervals = 0u;
            c->window_start = frame; c->window_intervals = c->window_ticks = 0u;
            result |= FM1_MC_SUSPECT;
        }
        if (c->intervals < 3u) ++c->intervals;
    }
    c->last_tick = frame; c->have_tick = 1u;
    if (c->running && c->locked && c->period_q16) {
        /* Slew a quarter of the nearest pulse phase error over future frames.
         * The bounded correction cannot make musical phase run backwards. */
        error = (int32_t)(c->phase_q16 & 65535u);
        if (error > 32768) error -= 65536;
        correction = -error / 4;
        if (correction > 8192) correction = 8192;
        if (correction < -8192) correction = -8192;
        c->phase_adjust_q16 = correction;
    }
    return result;
}
#endif
