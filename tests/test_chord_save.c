/* SAVE keeps chord notes: the chord block after the session record (docs/SESSION-CHORD-BLOCK.md), through
 * the real SAVE button and a cold start. Host only; the host store model is in tests/host.c. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

#define BLOCK 384u
#define PLAIN (sizeof(br_session_t))
static int32_t blk[2u * HALF_FRAMES];
static void tick(void)
{
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
}
static uint32_t steps[BR_SYNTH_PARTS][BR_STEPS];
static void snapshot(void) { for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) for (uint32_t i = 0; i < BR_STEPS; ++i) steps[p][i] = br_part[p].step[i]; }
static void save(void)
{
    uint32_t t;
    br_save_button_action();
    assert(br_save_pending);
    for (t = 0u; t < 8000u && br_save_pending; ++t) tick();
    assert(!br_save_pending && !strcmp(br_ui.message, "SESSION SAVED") && host_store[0] == 1u);
}
static void fresh(void)    /* all synth steps cleared, then a few notes switched on */
{
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) for (uint32_t i = 0; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
}
static void note(uint32_t p, uint32_t i, uint32_t n) { br_part[p].step[i] = BR_NOTE_STEP(n, 90) | (i == 5u ? BR_STEP_TIE : 0u); }
static void block_set(uint32_t p, uint32_t i, uint32_t v)
{
    uint8_t *b = host_store + 4 + PLAIN + 2u * (p * BR_STEPS + i);
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8);
}
static void cold(void) { br_app_init(); }

int main(void)
{
    uint32_t p, i;
    br_app_init();
    for (uint32_t t = 0; t < 50u; ++t) tick();

    /* (a) chords on two tracks survive SAVE and a cold start, word for word. */
    fresh();
    note(0, 0, 60); note(0, 5, 48); note(0, 63, 120); note(1, 9, 36); note(1, 10, 70); note(2, 3, 50);
    assert(br_step_chord_toggle(0, 0, 64) == BR_CHORD_ADDED && br_step_chord_toggle(0, 0, 67) == BR_CHORD_ADDED);
    assert(br_step_chord_toggle(0, 5, 55) == BR_CHORD_ADDED && br_step_chord_toggle(0, 5, 52) == BR_CHORD_ADDED && br_step_chord_toggle(0, 5, 59) == BR_CHORD_ADDED);
    assert(br_step_chord_toggle(0, 63, 124) == BR_CHORD_ADDED);
    assert(br_step_chord_toggle(1, 9, 40) == BR_CHORD_ADDED && br_step_chord_toggle(1, 10, 74) == BR_CHORD_ADDED);
    snapshot();
    host_store[0] = 0u; host_store_len = 0u;
    save();
    assert(host_store_len == PLAIN + BLOCK);
    fresh(); cold();
    for (p = 0; p < BR_SYNTH_PARTS; ++p) for (i = 0; i < BR_STEPS; ++i) assert(br_part[p].step[i] == steps[p][i]);
    assert(br_part[0].step[0] & BR_STEP_CHORD_MASK);
    printf("chords on two tracks: record %u B, every step word back ok\n", (unsigned)host_store_len);

    /* (b) no chords: the plain record. */
    for (p = 0; p < BR_SYNTH_PARTS; ++p) for (i = 0; i < BR_STEPS; ++i) br_part[p].step[i] &= ~BR_STEP_CHORD_MASK;
    host_store[0] = 0u; host_store_len = 0u;
    save();
    assert(host_store_len == PLAIN);
    printf("no chords: record %u B ok\n", (unsigned)host_store_len);

    /* (c) the plain record loads with no chord bits. */
    fresh(); cold();
    for (p = 0; p < BR_SYNTH_PARTS; ++p) for (i = 0; i < BR_STEPS; ++i) assert(!(br_part[p].step[i] & BR_STEP_CHORD_MASK));
    assert(br_part[0].step[0] & BR_STEP_ON);
    printf("plain record: no chord bits ok\n");

    /* (d) a non-canonical value clears that step's chord only; (e) an OFF step's block entry is ignored. */
    fresh(); note(0, 0, 60); note(0, 1, 62); note(1, 2, 40);
    assert(br_step_chord_toggle(0, 0, 64) == BR_CHORD_ADDED && br_step_chord_toggle(0, 1, 66) == BR_CHORD_ADDED);
    assert(br_step_chord_toggle(1, 2, 47) == BR_CHORD_ADDED);
    host_store[0] = 0u; host_store_len = 0u;
    save();
    assert(host_store_len == PLAIN + BLOCK);
    block_set(0, 1, 5u | 5u << 5);          /* offsets not ascending: not canonical */
    block_set(2, 7, 4u);                    /* step 7 of part 2 is off */
    block_set(0, 8, 4u);                    /* so is step 8 of part 0 */
    fresh(); cold();
    assert((br_part[0].step[0] & BR_STEP_CHORD_MASK) == 4u && br_part[0].step[0] & BR_STEP_ON);
    assert((br_part[0].step[1] & BR_STEP_ON) && !(br_part[0].step[1] & BR_STEP_CHORD_MASK) && BR_STEP_NOTE(br_part[0].step[1]) == 62u);
    assert((br_part[1].step[2] & BR_STEP_CHORD_MASK) == 7u);
    assert(br_part[2].step[7] == 0u && br_part[0].step[8] == 0u);
    for (p = 0; p < BR_SYNTH_PARTS; ++p) for (i = 0; i < BR_STEPS; ++i) assert(br_chord_word_valid(br_part[p].step[i]));
    printf("bad block value cleared, OFF step ignored, others kept ok\n");
#if defined(BR_TEST_INSTRUMENT_AUDIO)
    /* SAVE with a chord and settings absent from the historical app fixture. */
    br_midi_clock_out = 0u;
    br_midi_clock_hand = br_midi_clock_enabled = 1u;
    br_part[0].mod.lfo[0].target = BR_TARGET_MODEL;
    br_part[0].fx.delay_feedback = 61u;
    br_part[0].sound.delay = 23u;
    br_part[1].sound.delay = 82u;
    host_store[0] = 0u; host_store_len = 0u;
    save();
    assert(host_store_len == PLAIN + BLOCK);
    br_midi_clock_hand = br_midi_clock_enabled = 0u;
    br_part[0].mod.lfo[0].target = BR_TARGET_OFF;
    br_part[0].fx.delay_feedback = br_part[0].sound.delay = br_part[1].sound.delay = 0u;
    fresh(); cold();
    assert(br_part[0].step[0] & BR_STEP_CHORD_MASK);
    assert(br_midi_clock_enabled && br_midi_clock_hand && !br_midi_clock_out);
    assert(br_part[0].mod.lfo[0].target == BR_TARGET_MODEL);
    assert(br_fx_send_global(1u) && br_part[0].fx.delay_feedback == 61u);
    assert(br_part[0].sound.delay == 23u && br_part[1].sound.delay == 82u);
    puts("SAVE restores chords, clock mode, MODEL target and distinct global delay sends");
#endif
    puts("chord save passed");
    return 0;
}
