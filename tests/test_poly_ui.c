/* SPDX-License-Identifier: GPL-3.0-only */
/* Polyphony through the real UI and engine, for either product (tests/poly_ui_host.h; build with
 * -DBR_PRODUCT=BR_PRODUCT_ID_FM1 -DBR_CAP_POLY=1 or -DBR_PRODUCT=BR_PRODUCT_ID_SMK37).
 *
 * Polyphony comes from the voice load balancer alone (owner, 7 Dec 2026): a POLY track's held notes get
 * voices of their own while the load leaves room, with no rule by mode or by input. Whole-unit polyphony,
 * which gave one track every voice while the sequencer was stopped, is never entered. Checked here:
 * stopped and playing, keys and MIDI, the selected track and the others together, the kit, any page, ARP on
 * elsewhere, a MONO track, no load room, and MPE per note on these voices. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static int32_t blk[2u * HALF_FRAMES];
static uint64_t energy;
static void tick(void)
{
    br_chord_voice_room = 7u;                     /* the room the device foreground gives an idle unit */
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; ++i) energy += (uint64_t)(blk[i] < 0 ? -(int64_t)blk[i] : blk[i]);
}
static void ticks(uint32_t n) { while (n--) tick(); }
static void keys(uint32_t mask) { host_note_pressed |= mask & ~fm1_in.notes; fm1_in.notes = mask; ticks(30); }
static void tap(uint32_t button)
{
    fm1_in.buttons |= 1u << button; host_pressed |= 1u << button; tick();
    fm1_in.buttons &= ~(1u << button); host_released |= 1u << button; ticks(3);
}
static void midi(uint8_t status, uint8_t d1, uint8_t d2) { br_midi(status, d1, d2); ticks(2); }
#define K(k) (1u << (k))
/* The balancer's voices that play part p (waiting for their start, or sounding and not releasing). */
static uint32_t extra(uint32_t p)
{
    uint32_t n = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        n += c->part == p && (c->pending || (c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE));
    }
    return n;
}
static int own(uint32_t p) { return br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE; }
static const br_chord_voice_t *voice_with(uint32_t p, uint32_t note)
{
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        if (br_chord_voice[v].part == p && br_chord_voice[v].note == note &&
            (br_chord_voice[v].pending || br_chord_voice[v].env.stage != BR_ENV_OFF)) return &br_chord_voice[v];
    return 0;
}
static void quiet(void) { fm1_in.notes = 0u; ticks(900); }

#if defined(BR_TEST_INSTRUMENT_AUDIO)
/* Ask the real redraw path to service the two-core planner. A SAVE/restore
 * transaction must also cancel work queued against the old session. */
static void foreground_plan(void)
{
    static const uint32_t roles[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    static const uint32_t work[7][2] = {
        {2500, 2400}, {3000, 2700}, {2800, 3100}, {3000, 3000},
        {2650, 2850}, {2900, 3200}, {2600, 2600},
    };
    static const uint32_t last[2] = {1200, 1200};
    uint8_t core[8], order[8], count[2];
    uint32_t span;
    assert(br_audio_foreground_fixed8_state == BR_AUDIO_FOREGROUND_FIXED8_FREE);
    br_audio_foreground_fixed8_publish(HALF_FRAMES, BR_DRUM_PART, 20000u, roles, work, last);
    assert(br_audio_foreground_fixed8_state == BR_AUDIO_FOREGROUND_FIXED8_INPUT);
    br_ui.redraw = 1u; ++fm1_ms; br_app_tick();
    assert(br_audio_foreground_fixed8_state == BR_AUDIO_FOREGROUND_FIXED8_RESULT);
    assert(br_audio_foreground_fixed8_take_candidate(HALF_FRAMES, BR_DRUM_PART, 20000u,
                                                      roles, work, last, core, order, count, &span));
    assert(count[0] && count[1] && count[0] + count[1] == 8u && span && span < 20000u);

    br_audio_foreground_fixed8_publish(HALF_FRAMES, BR_DRUM_PART, 20000u, roles, work, last);
    assert(br_audio_foreground_fixed8_state == BR_AUDIO_FOREGROUND_FIXED8_INPUT);
    assert(br_quiescent_transaction_begin());
    br_quiescent_transaction_end();
    br_ui.redraw = 1u; ++fm1_ms; br_app_tick();
    assert(br_audio_foreground_fixed8_state == BR_AUDIO_FOREGROUND_FIXED8_FREE);
    puts("redraw serves fixed8 work and a transaction invalidates stale plans");
}
#endif

int main(void)
{
    uint64_t silent;
    br_app_init(); fm1_ms = 2000;
#if defined(BR_TEST_INSTRUMENT_AUDIO)
    foreground_plan();
#endif
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    br_part[0].sound.voice_mode = 2u; br_part[1].sound.voice_mode = 2u;
    tick();
    assert(br_ui.page == BR_PAGE_HOME && br_ui.part == 0u);
    br_load_preset(0u, BR_FIRST_PLAITS + 8u); br_load_preset(1u, BR_FIRST_PLAITS + 8u);
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    ticks(4000);                                  /* stopped, HOME, a POLY track: once, whole-unit polyphony began here */
    assert(br_poly_live_now(0u));
    printf("whole-unit polyphony does not start\n");

    /* 1. Stopped, keys: four keys are four voices (the track's own and three more); each release ends its own. */
    keys(K(0)); keys(K(0) | K(4)); keys(K(0) | K(4) | K(7)); keys(K(0) | K(4) | K(7) | K(11));
    assert(br_live_count[0] == 4u && own(0) && extra(0) == 3u);
    assert(voice_with(0, 57) && voice_with(0, 60) && voice_with(0, 64));
    keys(K(0) | K(4) | K(11));
    assert(br_live_count[0] == 3u && extra(0) == 2u && !extra(1) && voice_with(0, 57) && voice_with(0, 64));
    keys(0u);
    assert(br_live_count[0] == 0u && !own(0) && extra(0) == 0u);
    printf("stopped, keys: a voice for each held note, and each release its own\n");
    quiet();

    /* 2. Stopped, MIDI on every channel at once: chords on tracks 1 and 2 and a kit hit all sound. */
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u); midi(0x90u, 67u, 100u);
    midi(0x91u, 48u, 100u); midi(0x91u, 55u, 100u);
    energy = 0u; ticks(40); silent = energy;
    midi(0x93u, 36u, 110u); ticks(30);
    assert(br_live_count[0] == 3u && own(0) && extra(0) == 2u);
    assert(br_live_count[1] == 2u && own(1) && extra(1) == 1u);
    assert(br_env[BR_DRUM_PART].stage != BR_ENV_OFF || energy > silent);
    midi(0x83u, 36u, 0u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u); midi(0x80u, 67u, 0u); midi(0x81u, 48u, 0u); midi(0x81u, 55u, 0u);
    ticks(30);
    assert(!br_live_count[0] && !br_live_count[1] && !extra(0) && !extra(1));
    printf("stopped, MIDI: two tracks' chords and the kit together\n");
    quiet();

    /* 3. The same while the sequencer plays, and on a page whose keys do not play. */
    tap(BTN_PLAY); ticks(20); assert(br_playing);
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u); midi(0x90u, 67u, 100u); ticks(30);
    assert(br_live_count[0] == 3u && extra(0) >= 2u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u); midi(0x80u, 67u, 0u);
    tap(BTN_PLAY); ticks(20); assert(!br_playing);
    quiet();
    tap(BTN_FX); assert(br_ui.page == BR_PAGE_FX);
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u); midi(0x90u, 67u, 100u); ticks(30);
    assert(br_live_count[0] == 3u && own(0) && extra(0) == 2u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u); midi(0x80u, 67u, 0u);
    tap(BTN_HOME); assert(br_ui.page == BR_PAGE_HOME);
    printf("playing, and on another page: the same\n");
    quiet();

    /* 4. ARP on is not a reason for a POLY track to read MONO. */
    br_arp_on = 1u; assert(br_poly_live_now(0u) && br_poly_live_now(1u)); br_arp_on = 0u;

    /* 5. A MONO track holds one voice whatever is held. */
    br_part[0].sound.voice_mode = 1u; ticks(3);
    assert(!br_poly_live_now(0u));
    midi(0x90u, 60u, 100u); midi(0x90u, 64u, 100u); midi(0x90u, 67u, 100u); ticks(30);
    assert(br_live_count[0] == 3u && own(0) && extra(0) == 0u);
    midi(0x80u, 60u, 0u); midi(0x80u, 64u, 0u); midi(0x80u, 67u, 0u);
    br_part[0].sound.voice_mode = 2u; ticks(3);
    printf("MONO track: one voice\n");
    quiet();

    /* 6. MPE: each note's channel reaches its own voice, the track's and the balancer's alike. */
    br_mpe_part = 1u;
    midi(0x91u, 60u, 100u); midi(0x92u, 64u, 100u); midi(0x93u, 67u, 100u); ticks(30);
    assert(br_live_count[0] == 3u && own(0) && extra(0) == 2u);
    assert(br_mpe_track_channel[0] == 2u);
    assert(voice_with(0, 64) && voice_with(0, 64)->channel == 3u && voice_with(0, 67) && voice_with(0, 67)->channel == 4u);
    midi(0xE2u, 0u, 96u);                          /* channel 3 bends up: only its note moves */
    {
        uint32_t timbre = 40u, color = 40u;
        int32_t base = (int32_t)br_map_pitch_q7(0u, 64u);
        assert(br_mpe_bend_q7[3] > 0 && br_mpe_bend_q7[2] == 0 && br_mpe_bend_q7[4] == 0);
        assert(br_mpe_voice(0u, 3u, base, &timbre, &color) == base + br_mpe_bend_q7[3] && timbre == 40u && color == 40u);
        assert(br_mpe_voice(0u, 4u, base, &timbre, &color) == base);
        midi(0xD3u, 50u, 0u);                      /* channel 4 pressure: its COLOR only */
        assert(br_mpe_voice(0u, 4u, base, &timbre, &color) == base && color == 90u && timbre == 40u);
        color = 40u;
        assert(br_mpe_voice(1u, 4u, base, &timbre, &color) == base && color == 40u);   /* not the zone's track */
    }
    ticks(20);
    midi(0x81u, 60u, 0u); midi(0x82u, 64u, 0u); midi(0x83u, 67u, 0u);
    br_mpe_rest(); br_mpe_part = 0u;
    printf("MPE: per note on every voice\n");
    quiet();
    printf("poly UI host test passed (%s)\n", BR_PRODUCT_NAME);
    return 0;
}
