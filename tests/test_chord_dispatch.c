/* SPDX-License-Identifier: GPL-3.0-only */
/* Chord starts through the real foreground and audio callback. Room is the
 * value reported by the device foreground on each block, supplied here. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static int32_t block[2u * HALF_FRAMES];
static void tick(void)
{
    ++fm1_ms; br_app_tick();
    memset(block, 0, sizeof block);
    app_audio(block, HALF_FRAMES);
}
static void ticks(uint32_t n) { while (n--) tick(); }
static void play(void)
{
    fm1_in.buttons |= 1u << BTN_PLAY; host_pressed |= 1u << BTN_PLAY; tick();
    fm1_in.buttons &= ~(1u << BTN_PLAY); host_released |= 1u << BTN_PLAY; ticks(3);
}
static void setup(void)
{
    br_app_init(); fm1_ms = 2000u; br_chord_voice_room = 7u;
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    ticks(50);
    for (uint32_t p = 0u; p < BR_PARTS; ++p) {
        for (uint32_t i = 0u; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
        if (p < BR_SYNTH_PARTS) {
            br_sound_t s;
            br_preset_sound(BR_FIRST_PLAITS, &s);
            s.voice_mode = 2u; s.sustain = 100u;
            br_part[p].sound = s;
        }
        br_part[p].revision += 2u;
    }
    ticks(20);
}
static br_chord_voice_t *voice(uint32_t p, uint32_t note)
{
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part == p && c->note == note) return c;
    }
    return 0;
}
static uint32_t sounding(uint32_t p)
{
    uint32_t n = br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        n += c->part == p && !c->pending && c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE;
    }
    return n;
}
static void priority(uint32_t release)
{
    const uint32_t tag = 256u + 4u * 128u + 62u;
    setup(); play(); ticks(20);
    br_engine_note_on(2u, 50u, 100u); br_engine_note_on(0u, 48u, 100u); ticks(4);
    uint32_t refusals = br_chord_refusals, steals = br_chord_steals;
    br_chord_voice_room = 1u;
    br_engine_note_on_tagged(2u, 62u, 90u, tag); br_take_events();
    assert(voice(2, 62) && voice(2, 62)->pending && (br_live_notes[2][1].velocity & 0x80u));
    if (release) { br_engine_note_off_tagged(2u, 62u, tag); br_take_events(); }
    br_engine_note_on(0u, 64u, 99u); br_take_events();
    assert(br_chord_steals == steals + 1u && !voice(2, 62) && voice(0, 64));
    ticks(12);
    assert(sounding(0) == 2u && sounding(2) == 1u);
    assert(br_chord_refusals == refusals + 1u);
    if (release) assert(br_live_count[2] == 1u && br_env[2].note == 50u);
    else {
        assert(br_live_count[2] == 2u && br_live_notes[2][1].velocity == 90u);
        assert(br_env[2].note == 62u && br_mpe_track_channel[2] == 4u);
        br_engine_note_off_tagged(2u, 62u, tag); ticks(4);
        assert(br_env[2].note == 50u);
    }
    br_engine_note_off(2u, 50u); br_engine_note_off(0u, 48u); br_engine_note_off(0u, 64u); ticks(20);
    assert(!br_live_count[2] && !br_live_count[0] && !sounding(2) && !sounding(0));
    play();
}

/* T1 takes T3's extra voice, or an overrun fades it out. A second input
 * plays the same pitch while the first key is still down. */
static void retired(uint32_t overrun, uint32_t room)
{
    setup(); play(); ticks(20);
    br_engine_note_on(2u, 50u, 100u); br_engine_note_on(0u, 48u, 100u); ticks(4);
    br_engine_note_on(2u, 62u, 90u); ticks(12);
    uint32_t refused = br_chord_refusals, steals = br_chord_steals, kills = br_chord_kills;
    assert(sounding(2) == 2u);
    br_chord_voice_room = BR_CHORD_ROOM(0u, overrun, 0u);
    if (!overrun) {
        br_engine_note_on(0u, 64u, 99u); tick();
        assert(br_chord_work[2] && !br_chord_work[0]); /* T3's tail still renders while T1 waits */
    }
    ticks(12);
    assert(!voice(2, 62) && br_live_count[2] == 2u && sounding(2) == 1u);
    assert(br_chord_steals == steals + !overrun && br_chord_kills == kills + overrun);
    assert(br_chord_refusals == refused);
    br_chord_voice_room = BR_CHORD_ROOM(room, overrun, 0u);
    br_engine_note_on(2u, 62u, 95u); ticks(12);
    assert(br_live_count[2] == 2u && br_live_notes[2][1].count == 2u);
    assert((br_live_notes[2][1].velocity & 0x7fu) == 95u);
    if (room) assert(sounding(2) == 2u && br_chord_live_held(2, 62));
    else assert(sounding(2) == 1u && br_env[2].note == 62u && br_chord_refusals == refused + 1u);
    br_engine_note_off(2u, 62u); ticks(4);
    assert(br_live_notes[2][1].count == 1u && sounding(2) == (room ? 2u : 1u));
    br_engine_note_off(2u, 62u); ticks(4);
    assert(br_live_count[2] == 1u && sounding(2) == 1u && br_env[2].note == 50u);
    br_engine_note_off(2u, 50u); br_engine_note_off(0u, 48u);
    if (!overrun) br_engine_note_off(0u, 64u);
    ticks(12);
    assert(!sounding(0) && !sounding(2) && !br_live_count[0] && !br_live_count[2]);
    play();
}

static void fallback(void)
{
    setup();
    br_engine_note_on(0u, 60u, 101u); br_engine_note_on(0u, 64u, 100u); ticks(12);
    br_chord_voice_room = 0u;
    br_engine_note_on(0u, 67u, 100u); ticks(4);
    assert(br_live_count[0] == 3u && br_env[0].note == 67u && br_chord_live_held(0, 64));
    br_engine_note_off(0u, 67u); ticks(4);
    assert(br_env[0].note == 60u && sounding(0) == 2u && br_chord_live_held(0, 64));
    br_engine_note_off(0u, 60u); ticks(4);
    assert(sounding(0) == 1u && br_chord_live_held(0, 64));
    br_engine_note_off(0u, 64u); ticks(4);
    assert(!br_live_count[0] && !sounding(0));
}

static void burst(void)
{
    setup(); play(); ticks(20);
    uint32_t starts = br_chord_starts, refused = br_chord_refusals, most = 0u;
    br_chord_voice_room = 3u;
    for (uint32_t i = 0u; i < 4u; ++i) br_engine_note_on(0u, 60u + i * 3u, 100u);
    for (uint32_t t = 0u; t < 40u; ++t) {
        uint32_t before = br_chord_starts, pending = 0u;
        br_chord_voice_room = (t && t < 6u) ? 0u : 3u;
        tick();
        for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) pending += br_chord_voice[v].pending;
        assert(br_live_count[0] == 4u && pending + sounding(0) == 4u);
        uint32_t expected = t < 6u ? 0u : t < 9u ? t - 5u : 3u;
        assert(br_chord_starts - starts == expected);
        assert(br_chord_refusals == refused);
        if (br_chord_starts - before > most) most = br_chord_starts - before;
    }
    assert(br_chord_starts - starts == 3u && most == 1u && br_chord_refusals == refused);
    assert(sounding(0) == 4u);
    for (uint32_t i = 0u; i < 4u; ++i) br_engine_note_off(0u, 60u + i * 3u);
    ticks(10);
    assert(!sounding(0) && !br_live_count[0]);
    play();
}
static void room_producer(void)
{
    assert(BR_CHORD_VOICE_LOAD_MAX == 100000u && BR_CHORD_VOICE_COST == 8000u);
    for (uint32_t room = 1u; room <= 7u; ++room) {
        uint32_t peak = 0u, edge = 100000u - room * 8000u;
        assert(br_chord_room_reading(&peak, edge, 0u, 255u, 32767u) == BR_CHORD_ROOM(room, 255u, 65535u));
        uint32_t flags = BR_CHORD_WARM_SPARE && room == 1u ? 192u : 0u;
        assert(br_chord_room_reading(&peak, edge, edge + 1u, 256u, 32768u) == BR_CHORD_ROOM(room - 1u + flags, 0u, 32768u));
        assert(br_chord_room_reading(&peak, edge + 1u, 0u, 257u, 65537u) == BR_CHORD_ROOM(room - 1u, 1u, 32769u));
    }
    uint32_t peak = 0u;
    assert(br_chord_room_reading(&peak, 0u, 0u, 0u, 0u) == BR_CHORD_ROOM(7u, 0u, 32768u));
    assert(!(br_chord_room_reading(&peak, 128000u, 0u, 0u, 1u) & 255u));
    assert(!(br_chord_room_reading(&peak, 0u, 0u, 0u, 2u) & 255u) && peak == 127000u);
}

static void job_cost(void)
{
    br_audio_source_job_t track = {.part = 0u, .kind = BR_AUDIO_JOB_FUSED_TRACK};
    br_audio_source_job_t source = {.part = 0u, .kind = BR_AUDIO_JOB_TRACK_SOURCE};
    br_audio_source_job_t fx = {.part = 0u, .kind = BR_AUDIO_JOB_TRACK_FX};
    uint32_t previous = 0u, effects = 0u;
    setup();
    for (uint32_t k = 0u; k < 4u; ++k) {
        br_engine_note_on(0u, 60u + k * 3u, 99u); tick();
        if (k) assert(br_audio_fusion_job_signature(&track) == previous); /* still waiting */
        ticks(8);
        assert(sounding(0) == 1u + k && (br_chord_work[0] & 7u) == k);
        uint32_t signature = br_audio_fusion_job_signature(&track);
        assert(signature != previous);
        previous = signature;
        if (!k) effects = br_audio_fusion_job_signature(&fx);
        assert(br_audio_fusion_job_signature(&fx) == effects);
    }
    br_engine_note_off(0u, 60u); ticks(900);
    assert(br_env[0].stage == BR_ENV_OFF && plaits_quiet(br_dsp[0].plaits));
    assert(sounding(0) == 3u && br_audio_fusion_job_activity_class(&track) && br_audio_fusion_job_activity_class(&source));
    assert(br_audio_fusion_job_signature(&track) == previous);
    /* Change just one extra voice's model for a scheduler snapshot. */
    br_chord_voice_t *c = voice(0u, 63u);
    assert(c && !c->model);
    uint32_t src = br_audio_fusion_job_signature(&source);
    c->model = 1u; br_chord_voice_audit(BR_BLOCK);
    assert(br_audio_fusion_job_signature(&track) != previous && br_audio_fusion_job_signature(&source) != src);
    assert(br_audio_fusion_job_signature(&fx) == effects);
    c->model = 0u;
    for (uint32_t k = 1u; k < 4u; ++k) br_engine_note_off(0u, 60u + k * 3u);
    ticks(900);
    assert(!sounding(0) && !br_live_count[0] && !br_chord_work[0]);
}

static void diagnostic(void)
{
    uint8_t reply[128], bad = 1u;
    uint32_t n, words[BR_CHORD_DIAG_WORDS];
    setup();
    br_engine_note_on(0u, 60u, 100u); br_engine_note_on(0u, 64u, 100u); ticks(12);
    br_chord_voice_room = BR_CHORD_ROOM(0u, 0u, 0x8001u);
    br_chord_refusals = UINT32_MAX;
    br_engine_note_on(0u, 67u, 100u); ticks(2);
    assert(br_chord_refusals == 0u);
    assert(!fm1_app_command(0xbeu, &bad, 1u, reply, &n));
    for (uint32_t page = 0; page < BR_PAGE_COUNT; ++page) {
        br_ui.page = page;
        assert(fm1_app_command(0xbeu, 0, 0, reply, &n) && n == 52u);
        br_chord_voice_snapshot(words);
        assert(words[0] == 1u && words[1] == 7u && words[2] == br_chord_voice_room);
        assert(words[3] == br_chord_starts && words[4] == 0u && words[5] == br_chord_steals && words[6] == br_chord_kills);
        for (uint32_t i = 0u; i < n; ++i)
            assert(reply[i] == (uint8_t)(words[i / 4u] >> (8u * (i % 4u))));
        assert(voice(0, 64));
        uint32_t v = (uint32_t)(voice(0, 64) - br_chord_voice);
        assert(reply[32u + v] == 0u && reply[40u + v] == 64u);
        assert(br_live_count[0] == 3u && sounding(0) == 2u);
    }
    printf("0xBE returned all 13 words on %u pages\n", (unsigned)BR_PAGE_COUNT);
}

static uint32_t stamped(uint32_t ms, uint32_t load, uint32_t over)
{
    uint32_t peak = load;
    return br_chord_room_reading(&peak, load, load, over, ms);
}

/* Keep the bass pitch held and a recently released spare in voice 0.
 * Device-style stamps advance in six ms intervals across the wrap. */
static void prepare(uint32_t model)
{
    setup();
    br_sound_t s;
    br_preset_sound(BR_FIRST_PLAITS + model, &s);
    s.voice_mode = 2u; s.sustain = 100u; s.release = 0u;
    br_part[0].sound = s; br_part[0].revision += 2u;
    ticks(20);
    br_engine_note_on(0u, 60u, 96u); ticks(10);
    br_engine_note_on(0u, 64u, 96u); ticks(10);
    assert(sounding(0u) == 2u);
    br_engine_note_off(0u, 64u); ticks(60);
    assert(sounding(0u) == 1u && br_chord_voice[0].part == 255u);
    for (uint32_t t = 0; t < 5; ++t) {
        br_chord_voice_room = stamped(32738u + 6u * t, 92000u, 0u);
        tick();
    }
}

static void retrigger(uint32_t model, uint32_t load, uint32_t grant)
{
    prepare(model);
    uint32_t count = br_chord_starts, refusals = br_chord_refusals;
    br_engine_note_on(0u, 64u, 96u);
    for (uint32_t i = 0; i < 12u; ++i) {
        br_chord_voice_room = stamped(32768u + i * 6u, load, 0u);
        tick();
    }
    uint32_t words[BR_CHORD_DIAG_WORDS];
    br_chord_voice_snapshot(words);
    assert(words[2] == BR_CHORD_ROOM(load == 92000u, 0u, 32768u + 66u));
    assert(sounding(0u) == 1u + grant);
    assert(br_chord_starts - count == grant && br_chord_refusals - refusals == !grant);
    br_engine_note_off(0u, 64u); ticks(5);
    assert(br_env[0].note == 60u);
    printf("engine %u at %u ticks: grants %u refusals %u\n", model, load, grant, !grant);
}

static void warm(void)
{
    retrigger(7u, 92000u, 1u);
    retrigger(7u, 94000u, BR_CHORD_WARM_SPARE);
    retrigger(7u, 94001u, 0u);
    retrigger(9u, 92500u, BR_CHORD_WARM_SPARE);
    retrigger(9u, 92501u, 0u);
    retrigger(20u, 92001u, 0u); /* MODAL never gets an allowance */
#if BR_CHORD_WARM_SPARE
    prepare(7u);
    uint32_t word = stamped(32768u, 93000u, 0u);
    assert(br_chord_warm_spare(0u, word));
    assert(!br_chord_warm_spare(0u, word & 65535u)); /* missing stamp */
    assert(!br_chord_warm_spare(0u, stamped(32762u, 93000u, 0u))); /* stale */
    assert(!br_chord_warm_spare(0u, stamped(32790u, 93000u, 0u))); /* gap */
    assert(!br_chord_warm_spare(0u, stamped(32768u, 93000u, 1u))); /* overrun */
    br_chord_shed_wait = 1u;
    assert(!br_chord_warm_spare(0u, word));
    br_chord_shed_wait = 0u;
    br_quiet_part[1] = 0u;
    assert(!br_chord_warm_spare(0u, word)); /* mixed models */
    br_quiet_part[1] = 1u;
    br_cached_mod[0].lfo[0].target = BR_TARGET_MODEL;
    br_cached_mod[0].lfo[0].depth = 1u;
    assert(!br_chord_warm_spare(0u, word));
    br_cached_mod[0].lfo[0].depth = 0u;
    assert(br_chord_warm_spare(0u, word));
    plaits_skip_frames(br_chord_voice[0].header, 4u * FS);
    assert(!br_chord_warm_spare(0u, word));

    /* A stale or insufficient reading after reservation cannot be spent.
     * A fresh reading after dispatch recovers, persistent pressure falls
     * back to the player's higher note on the base voice. */
    for (uint32_t recover = 0u; recover <= 1u; ++recover) {
        prepare(7u);
        uint32_t count = br_chord_starts, refused = br_chord_refusals;
        br_engine_note_on(0u, 64u, 96u);
        br_chord_voice_room = word; tick();
        assert(voice(0u, 64u) && voice(0u, 64u)->pending);
        tick(); /* repeated stamp */
        assert(br_chord_starts == count && voice(0u, 64u)->pending);
        for (uint32_t t = 0; t < 12u; ++t) {
            br_chord_voice_room = stamped(32774u + t * 6u, recover ? 93000u : 96000u, 0u);
            tick();
            if (t < 3u) assert(br_chord_starts == count);
        }
        assert(br_chord_starts == count + recover && br_chord_refusals == refused + !recover);
        assert(br_env[0].note == (recover ? 60u : 64u));
    }
#endif
}


int main(void)
{
    assert(host_init_resources());
    warm();
    burst();
    priority(0);
    priority(1);
    for (uint32_t overrun = 0u; overrun < 2u; ++overrun) {
        retired(overrun, 0u);
        retired(overrun, 7u);
    }
    fallback();
    room_producer();
    job_cost();
    diagnostic();
    puts("chord dispatch: staggered recovery, waiting and retired notes, re-strikes and fallback passed");
    return 0;
}
