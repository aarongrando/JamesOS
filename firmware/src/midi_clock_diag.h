/* Private read-only 0xB3 clock diagnostic schema 2. */
#ifndef FM1_MIDI_CLOCK_DIAG_H
#define FM1_MIDI_CLOCK_DIAG_H
#define BR_CLOCK_DIAG_WORDS 23u
#define BR_CLOCK_FAIL_INVALID  (1u << 0) /* follower rejected an event */
#define BR_CLOCK_FAIL_LOST     (1u << 1) /* follower clock timeout */
#define BR_CLOCK_FAIL_ANCHOR   (1u << 2) /* DMA anchor, timestamp map or render */
#define BR_CLOCK_FAIL_OVERFLOW (1u << 3) /* ordered transport queue */
#define BR_CLOCK_FAIL_SPP      (1u << 4) /* unsupported song position */
/* 0 schema=2, 1 supported, 2..6 cumulative counts in flag order,
 * 7 last failure mask, 8 follower locked, 9 follower enabled for sequencing,
 * 10 measured BPM, 11 playback, 12 USB MIDI clock selected. Counts wrap at
 * 2^32 and survive Start/Stop/project changes until reboot; 0x61 does not reset.
 * 13 F8 processed; 14 rejected (follower rejected/invalid/lost/anchor); 15 suspect;
 * 16 interval count; 17 interval sum in frames modulo 2^32; 18 last,
 * 19 minimum, 20 maximum interval frames (all since boot); 21/22 follower
 * period Q16 frames per MIDI clock (low/high). Intervals are between mapped
 * F8 events, including rejected and suspect events. Anchor resets discard
 * the prior endpoint. They measure receipt timing, not sender generation. */

/* Why a followed clock stopped this unit's transport, since start-up: one word, kept in every build and read as
 * the eleventh word of the 0x60 reply (the audio load counters). 0x61 does not clear it.
 *   bits  0..19  five 4-bit counts in flag order: INVALID, LOST, ANCHOR, OVERFLOW, SPP; each stays at 15
 *   bits 20..23  suspect pulses that paused playback (it goes on at the next lock); stays at 15
 *   bits 24..28  the last failure's mask (BR_CLOCK_FAIL_*)
 *   bits 29..31  where the last ANCHOR failure came from (BR_CLOCK_ANCHOR_*), 0 if none yet
 * An ANCHOR failure is the audio side losing its place on the timer, not the sender's clock. */
#define BR_CLOCK_STOP_SUSPECT 5u      /* the count field of suspect pauses */
#define BR_CLOCK_ANCHOR_MAP     1u    /* an event's arrival time could not be put on the audio timeline */
#define BR_CLOCK_ANCHOR_EDGE    2u    /* an audio half began off its expected time, or its lead changed */
#define BR_CLOCK_ANCHOR_INIT    3u    /* the timeline could not be set up */
#define BR_CLOCK_ANCHOR_SERVICE 4u    /* the audio service asked: a skipped half, a render that was not OK,
                                       * pipeline mode, a contained worker fault */
#define BR_CLOCK_ANCHOR_LATE    5u    /* 1.1: more late or unobserved halves in a row than the ride-out allows
                                       * (BR_CLOCK_LATE_HALVES); EDGE is then a half off by more than a late one */
#define BR_CLOCK_ANCHOR_FROM(reason) (((reason) >> 8) & 7u)   /* carried above the flags in br_clock_fail's reason */
#define BR_CLOCK_ANCHOR_AT(from) ((uint32_t)(from) << 8)
#endif
