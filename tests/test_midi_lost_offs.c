/* SPDX-License-Identifier: GPL-3.0-only */
/* MIDI notes whose note-offs are lost (a pulled cable, a sender switched off with a key down).
 *  1. After SILENCE (JCP 53, and the SAVE button's silence by hand), striking one of those notes again and
 *     letting go ends it: the silence must not leave the lost note-off expected, or that off is taken for
 *     the old strike and the new one hangs.
 *  2. Active Sensing on the MIDI in jack (FM-1): once a sender has sent it (0xFE), more than BR_MIDI_SENSING_MS
 *     with no byte at all ends every note held from MIDI, with its release, and forgets their note-offs.
 * Either product: tests/poly_ui_host.h; see tests/run_midi_lost_offs.py. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static int32_t blk[2u * HALF_FRAMES];
static void tick(void)
{
    br_chord_voice_room = 7u;
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
}
static void ticks(uint32_t n) { while (n--) tick(); }
static void midi(uint8_t status, uint8_t d1, uint8_t d2) { br_midi(status, d1, d2); ticks(3); }
static int held(uint32_t p) { return br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE; }

int main(void)
{
    br_app_init(); fm1_ms = 2000;
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    br_part[0].sound.voice_mode = 1u;                    /* MONO: one voice, the track's own */
    tick();
    br_load_preset(0u, BR_FIRST_PLAITS + 8u); ticks(20);

    /* 1. A note whose off is lost, then silence, then the same note struck and let go. */
    midi(0x90u, 60u, 100u); ticks(20);
    assert(held(0));
    assert(es_silence_for_save());                       /* what SILENCE and the SAVE button do */
    ticks(20);
    assert(!held(0) && br_engine_quiet());
    midi(0x90u, 60u, 100u); ticks(20);
    assert(held(0));
    midi(0x80u, 60u, 0u); ticks(20);
    if (held(0)) { fprintf(stderr, "FAIL: after silence, the same note struck again does not end on its note-off\n"); return 1; }
    printf("silence forgets lost note-offs: a new strike ends on its own note-off\n");
    ticks(400);

#if BR_CAP_DIN_MIDI
    /* 2. Active Sensing: a sender that sends it, a chord held, then silence on the wire. */
    br_part[1].sound.voice_mode = 2u; br_load_preset(1u, BR_FIRST_PLAITS + 8u); ticks(20);
    host_sensing_byte(0xFEu);
    midi(0x91u, 60u, 100u); midi(0x91u, 64u, 100u); ticks(20);
    assert(held(1) && br_live_count[1] == 2u);
    for (uint32_t ms = 0u; ms < 250u; ms += 50u) { host_sensing_byte(0xFEu); ticks(50); }   /* still there */
    assert(held(1) && br_live_count[1] == 2u);
    ticks(BR_MIDI_SENSING_MS + 50u);                     /* the cable is pulled: nothing more arrives */
    assert(!held(1) && br_live_count[1] == 0u);
    for (uint32_t i = 0u; i < BR_MIDI_ROUTE_NOTES; ++i) assert(!br_midi_routes.note[i].channel);
    host_sensing_byte(0xFEu);                            /* plugged in again: notes play and end as usual */
    midi(0x91u, 60u, 100u); ticks(20); assert(held(1));
    midi(0x81u, 60u, 0u); ticks(40); assert(!held(1));
    ticks(BR_MIDI_SENSING_MS + 50u);                     /* and a sender that stops while nothing is held: nothing happens */
    assert(!held(1));
    /* A sender that never sends 0xFE is never timed out. */
    midi(0x91u, 62u, 100u); ticks(BR_MIDI_SENSING_MS * 3u); assert(held(1));
    midi(0x81u, 62u, 0u);
    printf("Active Sensing: a pulled cable ends the notes held from MIDI\n");
#endif
    puts("lost note-off checks passed");
    return 0;
}
