/* Live recording hold slots (instrument_ui.c br_record_hold_for): a synth track keeps 16 keyed entries
 * plus one overflow entry. Through the real app, host only; never touches hardware. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static uint32_t busy(uint32_t part)
{
    uint32_t n = 0u;
    for (uint32_t i = 0u; i <= BR_RECORD_HOLD_SLOTS; ++i) n += br_record_slot_busy(&br_record_hold[part].slot[i]);
    return n;
}
static void fresh(void)
{
    br_ui_recording_state_reset();
    br_recording = 1u; br_playing = 0u; br_ui.part = 0u; br_ui.cursor = 0u;
    for (uint32_t p = 0u; p < BR_PARTS; ++p) {
        br_part[p].length = 32u;
        for (uint32_t i = 0u; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
    }
}
static uint16_t begin(uint32_t note, uint32_t midi)
{
    uint16_t t = br_record_note_begin(0u, note, 100u, 0u, 0u, midi);
    assert(t);
    return t;
}

int main(void)
{
    br_app_init();
    for (uint32_t i = 0u; i < 20u; ++i) { ++fm1_ms; br_app_tick(); }

    /* 16 notes held and released, each recorded on its own step. */
    fresh();
    uint16_t tok[20];
    for (uint32_t i = 0u; i < 16u; ++i) {
        tok[i] = begin(40u + i, 0u);
        assert(br_record_hold_for(0u, 40u + i)->active && br_record_hold_for(0u, 40u + i)->generation == tok[i]);
    }
    {   /* step entry: notes held together are one step's chord (the first 4; the rest refused) */
        uint8_t n[BR_STEP_CHORD_NOTES];
        assert(br_step_chord_notes(0u, 0u, n) == 4u && n[0] == 40u && n[3] == 43u && !(br_part[0].step[1] & BR_STEP_ON));
    }
    assert(busy(0u) == 16u);
    for (uint32_t i = 16u; i-- > 0u;) {
        br_record_note_finish(0u, 40u + i, tok[i]);
        assert(!br_record_hold_for(0u, 40u + i)->active);
    }
    assert(busy(0u) == 0u);
    printf("16 held notes record and release ok\n");

    /* A 17th held note still records and leaves the first 16 alone. */
    fresh();
    for (uint32_t i = 0u; i < 16u; ++i) tok[i] = begin(40u + i, 0u);
    tok[16] = begin(100u, 0u);
    {   /* the 17th joins the held chord's step, which is full: the step keeps its 4 notes */
        uint8_t n[BR_STEP_CHORD_NOTES];
        assert(br_step_chord_notes(0u, 0u, n) == 4u && n[0] == 40u && n[3] == 43u);
    }
    for (uint32_t i = 0u; i < 16u; ++i) {
        br_record_hold_t *h = br_record_hold_for(0u, 40u + i);
        assert(h->active && h->generation == tok[i] && h->step == 0u);
    }
    assert(br_record_hold_for(0u, 100u)->active && br_record_hold_for(0u, 100u)->generation == tok[16]);
    br_record_note_finish(0u, 100u, tok[16]);
    assert(!br_record_hold_for(0u, 100u)->active);
    for (uint32_t i = 0u; i < 16u; ++i) {
        assert(br_record_hold_for(0u, 40u + i)->active);
        br_record_note_finish(0u, 40u + i, tok[i]);
        assert(!br_record_hold_for(0u, 40u + i)->active);
    }
    assert(busy(0u) == 0u);
    printf("17th held note records through the overflow entry, the first 16 undisturbed ok\n");

    /* Stale MIDI note-offs after a cancel survive the entry being reused by another note. */
    fresh();
    begin(60u, 1u);
    br_record_note_cancel_part(0u, 0u);                         /* the note's off is still owed */
    assert(!br_record_hold_for(0u, 60u)->active && br_record_hold_for(0u, 60u)->midi_stale_offs == 1u);
    begin(61u, 1u);                                              /* another note takes a different entry: 60's is busy */
    assert(br_record_hold_for(0u, 60u)->midi_stale_offs == 1u && br_record_hold_for(0u, 61u)->active);
    for (uint32_t i = 0u; i < 15u; ++i) begin(70u + i, 1u);     /* fill the rest of the list */
    assert(br_record_hold_for(0u, 60u)->midi_stale_offs == 1u); /* never reclaimed while owed */
    br_record_note_midi_off(0u, 60u, 1u);                            /* the swallowed off: clears the debt, no recording to finish */
    assert(br_record_hold_for(0u, 60u)->midi_stale_offs == 0u);
    assert(br_record_hold_for(0u, 61u)->active && br_record_hold_for(0u, 61u)->midi_source);
    br_record_note_midi_off(0u, 61u, 1u);
    assert(!br_record_hold_for(0u, 61u)->active);
    /* Retrigger while held: the old off is counted stale, the new hit stays held until its own off. */
    fresh();
    begin(60u, 1u); begin(60u, 1u);
    assert(br_record_hold_for(0u, 60u)->midi_stale_offs == 1u);
    for (uint32_t i = 0u; i < 15u; ++i) begin(70u + i, 1u);     /* 16 busy; 60 still keyed */
    assert(br_record_hold_for(0u, 60u)->active && br_record_hold_for(0u, 60u)->midi_stale_offs == 1u);
    br_record_note_midi_off(0u, 60u, 1u);                            /* the note's own off closes the newest hit */
    assert(!br_record_hold_for(0u, 60u)->active && br_record_hold_for(0u, 60u)->midi_stale_offs == 0u);
    assert(busy(0u) == 15u);
    printf("stale MIDI note-offs survive entry reuse ok\n");

    /* Cancel with clear_stale, then reset, clears everything. */
    fresh();
    for (uint32_t i = 0u; i < 5u; ++i) begin(50u + i, 1u);
    br_record_note_cancel_part(0u, 0u);
    assert(busy(0u) == 5u);
    br_record_note_cancel_part(0u, 1u);
    assert(busy(0u) == 0u);
    for (uint32_t i = 0u; i < 5u; ++i) begin(50u + i, 1u);
    br_record_note_cancel_all();
    assert(busy(0u) == 5u);
    br_ui_recording_state_reset();
    assert(busy(0u) == 0u && busy(1u) == 0u && busy(2u) == 0u);
    for (uint32_t l = 0u; l < BR_DRUM_LANES; ++l) assert(!br_record_kit_hold[l].active && !br_record_kit_hold[l].midi_stale_offs);
    printf("cancel and reset clear every entry ok\n");
    return 0;
}
