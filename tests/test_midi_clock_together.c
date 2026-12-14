/* The MIDI clock follower (firmware/src/midi_clock.h) with clock pulses a host delivered
 * together: one frame for each pulse of a group. Host only; the follower alone.
 *
 * The sender model: pulse k is due at k periods. A held pulse is delivered with the next
 * one, at that pulse's time, so a group shares the arrival of its last pulse, which is on
 * time. The harness does what the firmware does around the follower: it projects the phase
 * every 128 frames and stops at INVALID or LOST (instrument_audio.c, br_clock_event and
 * br_clock_project). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "midi_clock.h"

#define FS 44100u
#define PULSES 480
typedef char follower_size_unchanged[sizeof(fm1_midi_clock_t) == 160 ? 1 : -1];

static uint32_t seed_state = 1u;
static double uniform(void)
{
    seed_state ^= seed_state << 13; seed_state ^= seed_state >> 17; seed_state ^= seed_state << 5;
    return (seed_state & 0xffffffu) / (double)0x1000000;
}
static double period_of(double bpm) { return FS * 60.0 / (24.0 * bpm); }

typedef struct { int stopped, invalid, suspect, locked; double phase, period; } outcome_t;
static fm1_midi_clock_t clock_state;
static uint64_t projected;
static outcome_t outcome;
static void begin(void)
{
    fm1_mc_init(&clock_state, FS); projected = 0u; outcome = (outcome_t){0};
}
static void event(uint8_t status, uint64_t frame)
{
    uint32_t flags;
    if (outcome.stopped) return;
    while (projected + 128u < frame) {
        fm1_midi_clock_t copy = clock_state;
        projected += 128u;
        if ((!copy.have_tick && !copy.pending && !copy.running) || projected <= copy.now) continue;
        if (fm1_mc_advance(&copy, projected) & (FM1_MC_LOST | FM1_MC_INVALID)) { outcome.stopped = 1; return; }
    }
    if (!clock_state.have_tick && !clock_state.running && !clock_state.pending && frame > clock_state.now)
        clock_state.now = frame;
    flags = fm1_mc_event(&clock_state, status, frame);
    if (flags & FM1_MC_SUSPECT) ++outcome.suspect;
    if (flags & (FM1_MC_INVALID | FM1_MC_LOST)) outcome.stopped = 1;
    if (flags & FM1_MC_INVALID) outcome.invalid = 1;
    assert(clock_state.window_owed <= 11u && clock_state.counted <= 5u);
    assert(!clock_state.window_have || clock_state.window_ticks + 11u >= clock_state.window_intervals);
}
static void finish(void)
{
    outcome.locked = clock_state.locked && clock_state.running;
    outcome.phase = clock_state.phase_q16 / 65536.0;
    outcome.period = clock_state.period_q16 / 65536.0;
}

/* `before` pulses of clock, START, then PULSES pulses. held[k]: pulse k waits for pulse k + 1.
 * lost[k]: pulse k never arrives. jitter_ms: each arrival moved by up to that much either way. */
static uint8_t held[PULSES + 8], lost[PULSES + 8];
static void no_holds(void) { memset(held, 0, sizeof held); memset(lost, 0, sizeof lost); }
static void play(double period, int before, double jitter_ms)
{
    static uint64_t arrival[PULSES];
    double origin = 1000.0, spread = jitter_ms * FS / 1000.0;
    uint64_t last = 0u;
    int k;
    begin();
    for (k = 0; k < before; ++k) { last = (uint64_t)llround(origin + k * period); event(0xF8u, last); }
    origin += before * period;
    for (k = 0; k < PULSES; ++k)
        arrival[k] = (uint64_t)llround(origin + k * period +
                                       (k < PULSES - 4 && spread != 0.0 ? (uniform() * 2.0 - 1.0) * spread : 0.0));
    for (k = 0; k < PULSES; ++k) { if (arrival[k] < last) arrival[k] = last; last = arrival[k]; }
    for (k = PULSES - 2; k >= 0; --k) if (held[k]) arrival[k] = arrival[k + 1];
    event(0xFAu, arrival[0] - 1u);
    for (k = 0; k < PULSES; ++k) if (!lost[k]) event(0xF8u, arrival[k]);
    finish();
}
/* What br_clock_fail (instrument_audio.c) resets in the follower after INVALID or LOST, and
 * nothing else; the harness then goes on from `at`. */
static void fail_reset(double at)
{
    clock_state.running = clock_state.pending = clock_state.have_tick = 0u;
    clock_state.intervals = 0u; clock_state.locked = 0u;
    clock_state.probe_active = clock_state.probe_intervals = 0u; clock_state.multiple_run = 0u;
    clock_state.window_have = 0u; clock_state.window_intervals = 0u;
    outcome = (outcome_t){0}; projected = (uint64_t)llround(at);
}
/* Still playing, on the source's tempo, and on the pulse the source is on. */
static int good(double period)
{
    return !outcome.stopped && !outcome.suspect && outcome.locked &&
           fabs(outcome.phase - (PULSES - 1)) < 0.3 && fabs(outcome.period - period) < 0.02 * period;
}
static int failures;
static void expect(int ok, const char *what, int bpm, int before, int a, int b)
{
    if (ok) return;
    ++failures;
    fprintf(stderr, "FAIL %s: %d BPM, %d pulses before START, %d, %d: stopped %d suspect %d locked %d phase %.3f (want %d) period %.2f\n",
            what, bpm, before, a, b, outcome.stopped, outcome.suspect, outcome.locked, outcome.phase, PULSES - 1, outcome.period);
}

int main(void)
{
    static const int tempos[] = {60, 120, 300};
    int t, before, k, size, align, seed;
    for (t = 0; t < 3; ++t) {
        int bpm = tempos[t];
        double period = period_of(bpm);
        for (before = 0; before <= 96; before += 96) {
            no_holds(); play(period, before, 0.0); expect(good(period), "plain clock", bpm, before, 0, 0);
            /* One group of two, three or four, at each place in the first five beats: around
             * START, in both windows of the acquisition, at the lock (pulse 48) and after it. */
            for (size = 2; size <= 4; ++size)
                for (k = 0; k < 120; ++k) {
                    int j, ok;
                    no_holds(); for (j = 0; j < size - 1; ++j) held[k + j] = 1u;
                    play(period, before, 0.0); ok = good(period);
                    /* Known, and no worse than before pulses that came together were taken:
                     * with no clock before START, at 292 BPM and up, the first group of the
                     * acquisition is refused when the lock falls on its first pulse (its wait
                     * of two periods is within the jitter allowed for one). */
                    if (bpm == 300 && !before && size == 2 && k == 48) ok = outcome.stopped;
                    expect(ok, "one group", bpm, before, size, k);
                }
            /* A host that always delivers two, three or four at a time, each way the groups
             * can fall against START. */
            for (size = 2; size <= 4; ++size)
                for (align = 0; align < size; ++align) {
                    int j, ok;
                    no_holds();
                    for (k = align; k + size - 1 < PULSES - 6; k += size)
                        for (j = 0; j < size - 1; ++j) held[k + j] = 1u;
                    play(period, before, 0.0); ok = good(period);
                    /* Refused: with no clock before START and no pulse after the first alone,
                     * nothing tells this host from a clock sent `size` times. (Clock before START
                     * here is single pulses: the follower has locked before the groups begin.) */
                    if (!before && align < 2) ok = outcome.invalid;
                    expect(ok, "always groups", bpm, before, size, align);
                }
            /* Singles and groups mixed, each arrival up to 1 ms early or late, with and without
             * clock before START. */
            for (seed = 1; seed <= 400; ++seed) {
                double chance = seed % 3 == 0 ? 0.02 : seed % 3 == 1 ? 0.1 : 0.3;
                int ok;
                seed_state = (uint32_t)seed * 2654435761u + (uint32_t)bpm; if (!seed_state) seed_state = 1u;
                no_holds();
                for (k = 0; k < PULSES - 8; ++k)
                    if (uniform() < chance) {
                        int g = 1 + (int)(uniform() * (bpm == 60 ? 2 : 3)), j;
                        for (j = 0; j < g && k + j < PULSES - 8; ++j) held[k + j] = 1u;
                        k += g;
                    }
                play(period, before, 1.0); ok = good(period);
                /* Known, and so before a clock sent twice was refused (the ambiguous-gap check,
                 * not the sent-twice one): with no clock before START, at 300 BPM a stream is now
                 * and then refused, never followed wrong. */
                if (!before && bpm == 300 && !ok) ok = outcome.stopped && !outcome.locked;
                expect(ok, "mixed with jitter", bpm, before, seed, 0);
            }
        }
    }
    /* Locked, a group of five to eleven, the wait before it under the loss timeout (100 ms):
     * the wait was the group's, not a lost clock. Once at each place in a beat after the lock,
     * and a host that always delivers that many. Seven or more at a time used to be refused
     * (four periods at most, then over 3/2 of one) and stopped the clock with LOST. A wait
     * longer than the timeout is still a lost clock. */
    for (t = 150; t <= 300; t += 10) {
        double period = period_of(t);
        for (size = 5; size <= 11; ++size) {
            int j;
            if (size * period > FS / 10.0 + 2.0 * period) {
                no_holds(); for (j = 0; j < size - 1; ++j) held[130 + j] = 1u;
                play(period, 96, 0.0); expect(outcome.stopped, "locked, group after the timeout", t, 96, size, 130);
            }
            if (size * period + 2.0 > FS / 10.0) continue;
            for (k = 120; k < 144; ++k) {
                no_holds(); for (j = 0; j < size - 1; ++j) held[k + j] = 1u;
                play(period, 96, 0.0); expect(good(period), "locked, one long group", t, 96, size, k);
            }
            no_holds();
            for (k = 0; k + size - 1 < PULSES - 6; k += size) for (j = 0; j < size - 1; ++j) held[k + j] = 1u;
            play(period, 96, 0.0); expect(good(period), "locked, always long groups", t, 96, size, 0);
        }
    }
    /* Slow tempos, no clock before START, always in groups from the first pulse: the same
     * pulses as a clock sent twice or three times at a slower tempo. Refused. */
    for (size = 2; size <= 3; ++size)
        for (t = 30; t <= 90; t += 10) {
            int j; double period = period_of(t);
            no_holds();
            for (k = 0; k + size - 1 < PULSES - 6; k += size) for (j = 0; j < size - 1; ++j) held[k + j] = 1u;
            play(period, 0, 0.0); expect(outcome.invalid, "slow, always groups", t, 0, size, 0);
        }
    /* A clock sent twice or three times (every F8 repeated in one USB packet: one frame), from
     * start-up, with and without clock before START: refused (INVALID) before it locks, never
     * followed at two or three times the tempo, and never a silent wait. */
    for (size = 2; size <= 3; ++size)
        for (t = 30; t <= 300; t += 15)
            for (before = 0; before <= 96; before += 96) {
                double period = period_of(t), at = 1000.0; int j;
                begin();
                for (k = 0; k < before; ++k, at += period)
                    for (j = 0; j < size; ++j) event(0xF8u, (uint64_t)llround(at));
                event(0xFAu, (uint64_t)llround(at) - 1u);
                for (k = 0; k < PULSES && !outcome.stopped; ++k, at += period)
                    for (j = 0; j < size; ++j) event(0xF8u, (uint64_t)llround(at));
                finish();
                expect(outcome.invalid && !clock_state.locked && k <= 48, "clock sent more than once", t, before, size, k);
            }
    /* The same with every packet up to 1, 2 or 3 ms early or late (the jitter the follower
     * allows), from start-up and after ten seconds of clock before START. Seeds 13 to 16: each
     * copy after the first comes one 2 kHz poll (22 frames) later, as on the TRS input or when a
     * copy falls into the next USB transfer: about two times in three, one time in a hundred,
     * one in twenty, always. Refused, never followed at two or three times the tempo, never a
     * silent wait. */
    for (size = 2; size <= 3; ++size)
        for (t = 30; t <= 300; t += 15)
            for (before = 0; before <= 1; ++before)
                for (seed = 1; seed <= 16; ++seed) {
                    double period = period_of(t), at = 1000.0;
                    double spread = (seed <= 12 ? 1 + seed % 3 : seed % 3) * (FS / 1000.0);
                    double split = seed == 13 ? 0.64 : seed == 14 ? 0.01 : seed == 15 ? 0.05 : seed == 16 ? 1.0 : 0.0;
                    int ahead = before ? (int)(10.0 * FS / period) : 0, j;
                    uint64_t last = 0u, frame;
                    seed_state = (uint32_t)seed * 2654435761u + (uint32_t)(t * 8 + size * 2 + before);
                    begin();
                    for (k = 0; k < ahead + PULSES && !outcome.stopped; ++k, at += period) {
                        frame = (uint64_t)llround(at + (uniform() * 2.0 - 1.0) * spread);
                        if (frame <= last + 1u) frame = last + 2u;
                        if (k == ahead) event(0xFAu, frame - 1u);
                        for (j = 0; j < size; ++j) {
                            if (j && uniform() < split) frame += 22u;
                            event(0xF8u, frame);
                        }
                        last = frame;
                    }
                    finish();
                    expect(outcome.invalid && !clock_state.locked && k <= 48,
                           "clock sent more than once, jittered", t, ahead, size, seed);
                }
    /* No clock before START; START and the first n pulses in one packet, sent when the last of
     * them is due, then single pulses up to 0, 1 or 3 ms early or late: a host catching up, not
     * a clock sent twice. It locks on the source's tempo and counts every pulse. */
    for (size = 10; size <= 20; size += 2)
        for (t = 30; t <= 300; t += 30)
            for (seed = 0; seed < 3; ++seed) {
                double period = period_of(t);
                int j;
                seed_state = (uint32_t)(seed + 1) * 2654435761u + (uint32_t)(t * 32 + size);
                no_holds(); for (j = 0; j < size - 1; ++j) held[j] = 1u;
                play(period, 0, seed == 0 ? 0.0 : seed == 1 ? 1.0 : 3.0);
                expect(good(period), "START and a burst, then singles", t, 0, size, seed);
            }
    /* Refused, then a clock sent once on the same follower (nothing reset but what
     * br_clock_fail resets): it locks on the source's tempo. Then that clock is lost and a clock
     * sent twice follows: refused again. */
    for (t = 30; t <= 300; t += 30) {
        double period = period_of(t), at = 1000.0;
        int j;
        begin();
        for (k = 0; k < 96 && !outcome.invalid; ++k, at += period)
            for (j = 0; j < 2; ++j) event(0xF8u, (uint64_t)llround(at));
        expect(outcome.invalid && !clock_state.locked, "sent twice, refused", t, 0, 2, k);
        fail_reset(at);
        for (k = 0; k < 96; ++k, at += period) event(0xF8u, (uint64_t)llround(at));
        event(0xFAu, (uint64_t)llround(at) - 1u);
        for (k = 0; k < PULSES; ++k, at += period) event(0xF8u, (uint64_t)llround(at));
        finish();
        expect(good(period), "after a refusal, sent once", t, 96, 1, 0);
        at += 0.5 * FS;                   /* half a second without a pulse: lost */
        event(0xF8u, (uint64_t)llround(at));
        expect(outcome.stopped, "lost", t, 0, 1, 0);
        fail_reset(at);
        for (k = 0; k < 96 && !outcome.invalid; ++k, at += period)
            for (j = 0; j < 2; ++j) event(0xF8u, (uint64_t)llround(at));
        expect(outcome.invalid && !clock_state.locked, "lost, then sent twice", t, 0, 2, k);
    }
    /* Locked on single pulses, then the clock comes twice: the follower stays on the source's
     * tempo and counts only its pulses (a repeat adds no pulse to a phase that has passed it). */
    for (t = 0; t < 3; ++t) {
        double period = period_of(tempos[t]), at = 1000.0;
        begin();
        for (k = 0; k < 96; ++k, at += period) event(0xF8u, (uint64_t)llround(at));
        event(0xFAu, (uint64_t)llround(at) - 1u);
        for (k = 0; k < PULSES; ++k, at += period) {
            event(0xF8u, (uint64_t)llround(at));
            if (k >= PULSES / 2) event(0xF8u, (uint64_t)llround(at));
        }
        finish();
        expect(good(period), "locked, then the clock twice", tempos[t], 96, 2, 0);
    }
    /* No clock before START, a group right after it and another at the lock. */
    for (t = 0; t < 2; ++t) {
        double period = period_of(tempos[t + 1]);
        for (k = 44; k <= 50; ++k) {
            no_holds(); held[1] = held[2] = 1u; held[k] = held[k + 1] = held[k + 2] = 1u;
            play(period, 0, 0.0); expect(good(period), "groups after START and at the lock", tempos[t + 1], 0, k, 0);
        }
    }
    /* A pulse truly lost in the first beat is not hidden by pulses that come together later:
     * the follower refuses, as it does without them. Never a silent pulse off. */
    for (k = 1; k <= 3; ++k)
        for (seed = 1; seed <= 200; ++seed) {
            double period = period_of(120);
            seed_state = (uint32_t)seed * 2246822519u + (uint32_t)k;
            no_holds(); lost[k] = 1u; held[30] = 1u;
            play(period, 0, 1.0);
            expect(outcome.stopped || fabs(outcome.phase - (PULSES - 1)) < 0.3, "lost pulse and a group", 120, 0, k, seed);
        }
    /* A host that always delivers pairs, and the tempo halves: the long gaps are a slower
     * clock, not only the pairs' wait. The follower finds the new tempo. */
    {
        double fast = period_of(120), slow = period_of(60), at = 1000.0;
        begin();
        for (k = 0; k < 96; ++k) { event(0xF8u, (uint64_t)llround(at)); at += fast; }
        event(0xFAu, (uint64_t)llround(at) - 1u);
        for (k = 0; k < 96; k += 2) { at += 2.0 * fast; event(0xF8u, (uint64_t)llround(at)); event(0xF8u, (uint64_t)llround(at)); }
        for (k = 0; k < 480; k += 2) { at += 2.0 * slow; event(0xF8u, (uint64_t)llround(at)); event(0xF8u, (uint64_t)llround(at)); }
        finish();
        expect(!outcome.stopped && outcome.suspect && outcome.locked && fabs(outcome.period - slow) < 0.02 * slow,
               "pairs, tempo halves", 60, 96, 0, 0);
    }
    /* START with its first pulses in the same packet, the follower already locked: they are
     * the first pulses of the bar, not the downbeat again. CONTINUE the same. */
    for (size = 2; size <= 3; ++size) {
        double period = period_of(120), at = 1000.0; int sent;
        begin();
        for (k = 0; k < 96; ++k) { event(0xF8u, (uint64_t)llround(at)); at += period; }
        at += (size - 2) * period;
        event(0xFAu, (uint64_t)llround(at));
        for (k = 0; k < size; ++k) event(0xF8u, (uint64_t)llround(at));
        for (sent = size; sent < 200; ++sent) { at += period; event(0xF8u, (uint64_t)llround(at)); }
        event(0xFCu, (uint64_t)llround(at) + 1u);
        at += 4.0 * period;
        event(0xFBu, (uint64_t)llround(at));
        event(0xF8u, (uint64_t)llround(at)); event(0xF8u, (uint64_t)llround(at));
        finish();
        /* 200 pulses after START end on pulse 199. CONTINUE takes up there at its first
         * pulse; the one that came with it is pulse 200. */
        expect(!outcome.stopped && fabs(outcome.phase - 200.0) < 0.3, "START and CONTINUE with a group", 120, 96, size, 0);
    }
    if (failures) { fprintf(stderr, "%d case(s) failed\n", failures); return 1; }
    puts("MIDI clock: pulses delivered together are counted (follower checks passed)");
    return 0;
}
