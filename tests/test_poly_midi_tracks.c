/* SPDX-License-Identifier: GPL-3.0-only */
/* POLY on a track must not silence the other MIDI channels (owner, 7 Dec 2026). With whole-unit polyphony
 * on track 1 and the sequencer stopped, a note that arrives over MIDI for another track or for the kit makes
 * polyphony let go, and then sounds; polyphony stays away while such notes keep coming and comes back
 * some seconds after the last one. Notes for the polyphonic track itself change nothing.
 * Either product: see tests/poly_ui_host.h and tests/run_poly_midi_tracks.py. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static int32_t blk[2u * HALF_FRAMES];
static uint64_t energy;
static void tick(void)
{
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; ++i) energy += (uint64_t)(blk[i] < 0 ? -(int64_t)blk[i] : blk[i]);
}
static void ticks(uint32_t n) { while (n--) tick(); }
static void midi(uint8_t status, uint8_t d1, uint8_t d2) { br_midi(status, d1, d2); ticks(2); }
static uint32_t wait_poly(uint32_t want, uint32_t limit)
{
    while (limit-- && br_poly_mode_active() != want) tick();
    return br_poly_mode_active() == want;
}
static uint32_t poly_voices(void)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < BR_POLY_VOICES; ++i)
        n += br_poly_scheduler.envelope[i].stage != BR_ENV_OFF && br_poly_scheduler.envelope[i].stage != BR_ENV_RELEASE;
    return n;
}
#define YIELD_TICKS (8u * 44100u / HALF_FRAMES)

int main(void)
{
    uint64_t quiet;
    br_app_init(); fm1_ms = 2000;
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    br_part[0].sound.voice_mode = 2u;
    tick();
    br_load_preset(0u, BR_FIRST_PLAITS + 8u); br_load_preset(1u, BR_FIRST_PLAITS + 8u);
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS); ticks(3);
    assert(wait_poly(1u, 4000u));

    /* 1. The polyphonic track's own channel: three notes, three voices, polyphony stays. */
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u); midi(0x90u, 67u, 100u);
    assert(br_poly_mode_active() && poly_voices() == 3u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u); midi(0x80u, 67u, 0u);
    assert(br_poly_mode_active() && poly_voices() == 0u);
    printf("own channel: polyphony stays\n");
    ticks(600);

    /* 2. A note for track 2: polyphony lets go and the note sounds on track 2. */
    energy = 0u; ticks(50); quiet = energy;
    br_midi(0x91u, 62u, 100u);
    assert(wait_poly(0u, 400u));
    ticks(40);
    assert(br_env[1].stage != BR_ENV_OFF && br_env[1].stage != BR_ENV_RELEASE && br_env[1].note == 62u);
    energy = 0u; ticks(50);
    assert(energy > quiet * 4u + 100000u);
    midi(0x81u, 62u, 0u); ticks(20);
    assert(br_env[1].stage == BR_ENV_OFF || br_env[1].stage == BR_ENV_RELEASE);
    printf("another track's note: polyphony let go, the note sounded and ended\n");

    /* 3. A kit hit over MIDI sounds too, and track 1 still plays (now with the engine every track has). */
    ticks(600); energy = 0u; ticks(50); quiet = energy;
    midi(0x93u, 36u, 110u); energy = 0u; ticks(50);
    assert(energy > quiet * 4u + 100000u);
    midi(0x83u, 36u, 0u);
    ticks(600); energy = 0u; ticks(50); quiet = energy;
    midi(0x90u, 60u, 100u); energy = 0u; ticks(50);
    assert(!br_poly_mode_active() && energy > quiet * 4u + 100000u);
    midi(0x80u, 60u, 0u);
    printf("kit and track 1 sound while polyphony is away\n");

    /* 4. Polyphony stays away while such notes keep coming, and returns some seconds after the last. */
    midi(0x91u, 62u, 100u); midi(0x81u, 62u, 0u);
    for (uint32_t i = 0u; i < 4u; ++i) {
        ticks(YIELD_TICKS / 2u);
        assert(!br_poly_mode_active());
        midi(0x91u, 62u, 100u); midi(0x81u, 62u, 0u);
    }
    ticks(YIELD_TICKS / 2u);
    assert(!br_poly_mode_active());
    assert(wait_poly(1u, YIELD_TICKS + 4000u));
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u);
    assert(poly_voices() == 2u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u);
    printf("polyphony came back after the other tracks went quiet\n");

    puts("POLY and the other MIDI channels: checks passed");
    return 0;
}
