/* A note keeps the engine it started on (owner, 8 Dec 2026). MODEL modulation moves a track's engine, and an
 * engine switched under a sounding note starts with nothing sounding: STRING, MODAL and the drums stay silent
 * until a note strikes them. So the change takes hold at the next note: the track's own voice takes the
 * modulated engine in the block its next note starts in or while it sounds nothing (br_model_mono_limit), a
 * chord voice in its start block (br_chord_voice_mix, br_model_next). Through the real app: PLAY, the
 * sequencer, the audio callback. Built twice by run_model_per_note.py: with the global delay (both products)
 * and with a delay per track. Host only; never touches hardware. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>
#if !BR_CHORD_VOICE || !BR_MODEL_MOD
#error "requires chord voices and MODEL modulation"
#endif

#define PARTICLES 18u
#define STRING 19u
#define MODAL 20u
#define LOW 0x80000000u                             /* the square LFO's phase for one engine below the track's */
#define HIGH 0u                                     /* and for one above */

static int32_t blk[2u * HALF_FRAMES];
static double energy;
static uint32_t lfo_phase[BR_SYNTH_PARTS];
static void tick(void)
{
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) br_mod_state[p].phase[0] = lfo_phase[p];
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; ++i) energy += (double)blk[i] * (double)blk[i];
}
static void ticks(uint32_t n) { while (n--) tick(); }
static double window(uint32_t n) { energy = 0.0; ticks(n); return energy / n; }
static void tap(uint32_t button)
{
    fm1_in.buttons |= 1u << button; host_pressed |= 1u << button; tick();
    fm1_in.buttons &= ~(1u << button); host_released |= 1u << button; ticks(3);
}
static void sound(uint32_t part, uint32_t model)
{
    br_sound_t s;
    br_preset_sound(BR_FIRST_PLAITS + model, &s);
    s.voice_mode = 1u;
    br_part[part].sound = s; br_part[part].revision += 2u;
}
/* One engine up or down: a square LFO on MODEL, 6 of 127 deep (23 engines * 6 / 127 rounds to 1). */
static void model_lfo(uint32_t part, uint32_t on)
{
    br_part[part].mod.lfo[0].wave = BR_WAVE_SQUARE; br_part[part].mod.lfo[0].rate = 0u;
    br_part[part].mod.lfo[0].depth = on ? 6u : 0u;
    br_part[part].mod.lfo[0].target = on ? BR_TARGET_MODEL : BR_TARGET_OFF;
    br_part[part].revision += 2u;
}
static void clear(void)
{
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        for (uint32_t i = 0; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
        br_part[p].sound.delay = 0u;
        br_part[p].length = 16u; br_part[p].revision += 2u;
    }
}
static void step(uint32_t p, uint32_t i, uint32_t root, uint32_t chord, uint32_t steps)
{
    br_part[p].step[i] = BR_NOTE_STEP(root, 100);
    if (chord) {
        assert(br_step_chord_toggle(p, i, root + 4u) == BR_CHORD_ADDED);
        assert(br_step_chord_toggle(p, i, root + 7u) == BR_CHORD_ADDED);
        assert(br_step_chord_toggle(p, i, root + 11u) == BR_CHORD_ADDED);
    }
    br_step_length_set(p, i, 0u, steps * 16u);
    br_part[p].revision += 2u;
}
static int32_t own(uint32_t part) { return plaits_active_engine(br_dsp[part].plaits); }
/* The started chord voices of `part`, and how many of them play `engine`. */
static uint32_t voices(uint32_t part, int32_t engine, uint32_t *on_engine)
{
    uint32_t n = 0;
    *on_engine = 0u;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part != part || c->pending) continue;
        ++n;
        *on_engine += plaits_active_engine(c->header) == engine && c->model == (uint8_t)engine;
    }
    return n;
}
static void stop_wait(void)                       /* stopped, and every voice idle (3 s of quiet for some engines) */
{
    uint32_t busy = 1u;
    if (br_playing) { tap(BTN_PLAY); assert(!br_playing); }
    for (uint32_t t = 0; t < 6000u && busy; ++t) {
        tick(); busy = 0u;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) busy |= br_chord_voice[v].part != 255u;
        for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) busy |= br_env[p].stage != BR_ENV_OFF;
    }
    assert(!busy);
}
static void start(void) { br_chord_voice_room = 7u; tap(BTN_PLAY); assert(br_playing); }

int main(void)
{
    uint32_t t, n, on, starts, kills, refusals;
    double before, after;
    br_app_init();
    ticks(50);

    /* A chord held on PARTICLES, then MODEL moves the track to MODAL, which only sounds when struck. The
     * track's own voice and its three chord voices keep PARTICLES and keep sounding; nothing is stopped. */
    sound(0, STRING); sound(1, 13); sound(2, 0); clear();
    step(0, 0, 60, 1u, 4u); step(0, 8, 62, 1u, 4u);
    model_lfo(0, 1u); lfo_phase[0] = LOW; ticks(20);
    assert(br_chord_model_ok(0, STRING) == 2u);
    starts = br_chord_starts; kills = br_chord_kills; refusals = br_chord_refusals;
    start();
    for (t = 0; t < 30u && br_chord_starts < starts + 3u; ++t) tick();
    assert(br_chord_starts == starts + 3u && br_chord_refusals == refusals);
    ticks(4);
    assert(own(0) == (int32_t)PARTICLES && voices(0, PARTICLES, &on) == 3u && on == 3u);
    assert(br_model_next[0] == BR_FIRST_PLAITS + PARTICLES);
    before = window(10);
    lfo_phase[0] = HIGH;
    ticks(2);
    assert(br_model_next[0] == BR_FIRST_PLAITS + MODAL);                     /* what a new note would take */
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + PARTICLES);     /* what the sounding one plays */
    after = window(10);
    assert(own(0) == (int32_t)PARTICLES && voices(0, PARTICLES, &on) == 3u && on == 3u);
    assert(br_chord_kills == kills && br_chord_starts == starts + 3u);
    assert(before > 1.0e6 && after > before / 8.0);                           /* still sounding, not cut off */
    printf("  held chord, MODEL moved to MODAL: level %.0f before, %.0f after, every voice still on PARTICLES\n", before, after);

    /* The next chord (step 9) takes the new engine: the track's own voice in the block its note starts in,
     * each chord voice in its start block. MODAL is struck by those note starts, so it sounds. */
    for (t = 0; t < 400u && br_chord_starts < starts + 6u; ++t) tick();
    assert(br_chord_starts == starts + 6u);
    ticks(2);
    assert(own(0) == (int32_t)MODAL);
    n = voices(0, MODAL, &on);
    assert(n == 3u && on == 3u);
    after = window(10);
    assert(after > 1.0e6);
    assert(br_chord_kills == kills);
    printf("  next chord: the track's voice and its three chord voices start on MODAL, level %.0f\n", after);

    /* Back down while that chord sounds: it stays on MODAL; the chord after it (step 1 again) is PARTICLES. */
    lfo_phase[0] = LOW; ticks(3);
    assert(own(0) == (int32_t)MODAL && voices(0, MODAL, &on) == 3u && on == 3u);
    for (t = 0; t < 400u && br_chord_starts < starts + 9u; ++t) tick();
    assert(br_chord_starts == starts + 9u);
    ticks(2);
    assert(own(0) == (int32_t)PARTICLES && voices(0, PARTICLES, &on) == 3u && on == 3u);
    assert(br_chord_kills == kills);
    printf("a note keeps the engine it started on; MODEL takes hold at the next note ok\n");

    /* A track that sounds nothing takes the engine as it moves, so its next note needs no change. */
    stop_wait();
    lfo_phase[0] = HIGH; ticks(3);
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + MODAL && br_model_mono_applied[0] == BR_FIRST_PLAITS + MODAL);
    lfo_phase[0] = LOW; ticks(3);
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + PARTICLES);
    printf("a silent track follows MODEL as it moves ok\n");

    /* With the modulation taken off under a sounding note, the note still keeps its engine; the next one
     * plays the track's own (STRING). */
    clear(); step(0, 0, 60, 0u, 6u); step(0, 8, 62, 0u, 4u);
    lfo_phase[0] = HIGH; ticks(5);
    start();
    for (t = 0; t < 30u && br_env[0].stage == BR_ENV_OFF; ++t) tick();
    ticks(3);
    assert(own(0) == (int32_t)MODAL);
    model_lfo(0, 0u); ticks(6);
    assert(own(0) == (int32_t)MODAL && br_effective_sound[0].preset == BR_FIRST_PLAITS + MODAL);
    assert(br_model_next[0] == BR_FIRST_PLAITS + STRING);
    for (t = 0; t < 400u && own(0) != (int32_t)STRING; ++t) tick();
    assert(own(0) == (int32_t)STRING && br_env[0].stage != BR_ENV_OFF);
    printf("MODEL modulation taken off under a note: the note keeps its engine, the next is the track's own ok\n");

    /* A sound replaced by hand is taken by the track's own voice at once, as before; the chord voices that
     * sound keep the engine they started on until their notes end, and none is stopped. */
    stop_wait();
    sound(0, 0); sound(1, 13); sound(2, 8); clear(); step(0, 0, 60, 1u, 12u);
    ticks(20);
    starts = br_chord_starts; kills = br_chord_kills;
    start();
    for (t = 0; t < 30u && br_chord_starts < starts + 3u; ++t) tick();
    assert(br_chord_starts == starts + 3u);
    ticks(4);
    assert(own(0) == 0 && voices(0, 0, &on) == 3u && on == 3u);
    before = window(10);
    br_part[0].sound.preset = (uint8_t)(BR_FIRST_PLAITS + 8u); br_part[0].revision += 2u;
    ticks(6);
    after = window(10);
    assert(own(0) == 8 && voices(0, 0, &on) == 3u && on == 3u && br_chord_kills == kills);
    assert(after > before / 8.0);
    printf("a sound replaced by hand: the track's voice at once, its sounding chord voices at their next notes ok\n");
    stop_wait();

    /* The rule pinned block by block: a note held on PARTICLES while MODEL asks for MODAL keeps PARTICLES
     * in every block, through its release too; a new note takes MODAL in the block it starts in. Played
     * notes on a MONO track. */
    sound(0, STRING); sound(1, 13); sound(2, 0); clear(); model_lfo(0, 1u); lfo_phase[0] = LOW; ticks(20);
    br_engine_note_on(0u, 48u, 100u); ticks(4);
    assert(own(0) == (int32_t)PARTICLES && br_env[0].stage != BR_ENV_OFF);
    lfo_phase[0] = HIGH;
    for (t = 0; t < 30u; ++t) { tick(); assert(own(0) == (int32_t)PARTICLES && br_model_next[0] == BR_FIRST_PLAITS + MODAL); }
    br_engine_note_on(0u, 52u, 100u); tick();
    assert(br_env[0].note == 52u && own(0) == (int32_t)MODAL && br_env[0].stage != BR_ENV_OFF);
    ticks(4); assert(own(0) == (int32_t)MODAL);
    /* Its release keeps MODAL while MODEL asks for PARTICLES; after it, the silent voice follows. */
    br_engine_note_off(0u, 52u); br_engine_note_off(0u, 48u); tick();
    assert(br_env[0].stage == BR_ENV_RELEASE);
    lfo_phase[0] = LOW;
    for (t = 0; t < 2000u && br_env[0].stage != BR_ENV_OFF; ++t) { assert(own(0) == (int32_t)MODAL); tick(); }
    assert(br_env[0].stage == BR_ENV_OFF);
    ticks(2);
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + PARTICLES);
    printf("a held note keeps its engine block by block, its release too; the next note takes the new one ok\n");

    /* A played chord on a POLY track: the first key is the track's own voice, on PARTICLES. MODEL moves to
     * MODAL while it is held; the next key gets a chord voice that starts on MODAL, struck, and sounds, while
     * the own voice keeps PARTICLES. */
    stop_wait();
    br_part[0].sound.voice_mode = 2u; br_part[0].revision += 2u; lfo_phase[0] = LOW; ticks(20);
    br_chord_voice_room = 7u;
    starts = br_chord_starts; kills = br_chord_kills;
    br_engine_note_on(0u, 48u, 100u); ticks(4);
    assert(own(0) == (int32_t)PARTICLES && br_env[0].stage != BR_ENV_OFF);
    lfo_phase[0] = HIGH; ticks(3);
    before = window(10);
    br_engine_note_on(0u, 55u, 100u);
    for (t = 0; t < 20u && br_chord_starts < starts + 1u; ++t) { br_chord_voice_room = 7u; tick(); }
    assert(br_chord_starts == starts + 1u);
    after = window(10);
    assert(own(0) == (int32_t)PARTICLES);
    n = voices(0, MODAL, &on);
    assert(n == 1u && on == 1u && br_chord_kills == kills);
    assert(after > 2.0 * before);                       /* the struck MODAL note is heard over the own voice */
    printf("played chord: the held key stays on PARTICLES, the new key's voice starts on MODAL and sounds (%.0f against %.0f) ok\n", after, before);

    /* A played note that waits for load room and is given up goes to the track's own voice, which holds
     * PARTICLES. It is struck there, on PARTICLES, after this block's engine change was decided: it keeps
     * PARTICLES in the blocks after it too, however long MODEL asks for MODAL. */
    br_engine_note_off(0u, 55u); br_engine_note_off(0u, 48u);
    stop_wait();
    lfo_phase[0] = LOW; ticks(4);
    br_chord_voice_room = 7u;
    br_engine_note_on(0u, 48u, 100u); ticks(4);
    assert(own(0) == (int32_t)PARTICLES);
    lfo_phase[0] = HIGH; ticks(3);
    refusals = br_chord_refusals;
    br_chord_voice_room = 1u;
    br_engine_note_on(0u, 55u, 100u); tick();
    for (t = 0; t < 30u && br_chord_refusals == refusals; ++t) { br_chord_voice_room = 0u; tick(); assert(own(0) == (int32_t)PARTICLES); }
    assert(br_chord_refusals == refusals + 1u && br_env[0].note == 55u);   /* handed to the own voice */
    for (t = 0; t < 20u; ++t) { br_chord_voice_room = 0u; tick(); assert(own(0) == (int32_t)PARTICLES && br_env[0].note == 55u); }
    br_chord_voice_room = 7u;
    br_engine_note_off(0u, 55u); br_engine_note_off(0u, 48u);
    printf("a played note given up for load room is struck on the own voice's engine and keeps it ok\n");

    /* Two tracks start chords in one block with a moved engine. One track's own voice changes in a block;
     * the other keeps its engine for this note. Each chord is one engine: its voices start on what their
     * track's own voice plays for that step. */
    stop_wait();
    br_part[0].sound.voice_mode = 1u;
    sound(0, STRING); sound(1, STRING); sound(2, 0); clear();
    for (uint32_t q = 0; q < 2u; ++q) {
        for (uint32_t i = 0; i < 16u; i += 4u) {
            uint32_t root = 48u + 12u * q + i / 2u;      /* a new pitch each step, so a start can be seen */
            br_part[q].step[i] = BR_NOTE_STEP(root, 100);
            assert(br_step_chord_toggle(q, i, root + 7u) == BR_CHORD_ADDED);
            br_step_length_set(q, i, 0u, 6u * 16u);       /* each note still sounds when the next starts */
        }
        br_part[q].revision += 2u;
    }
    model_lfo(0, 1u); model_lfo(1, 1u); lfo_phase[0] = lfo_phase[1] = LOW; ticks(20);
    starts = br_chord_starts; kills = br_chord_kills;
    start();
    for (t = 0; t < 30u && br_chord_starts < starts + 2u; ++t) tick();
    assert(br_chord_starts == starts + 2u);
    ticks(3);
    assert(own(0) == (int32_t)PARTICLES && own(1) == (int32_t)PARTICLES);
    lfo_phase[0] = lfo_phase[1] = HIGH;
    {
        uint32_t step_note0 = br_env[0].note, kept = 0u, checked = 0u, step_half = 0u;
        /* until both tracks' next notes (step 5) have started: one engine change in that block */
        for (t = 0; t < 400u && br_env[0].note == step_note0; ++t) {
            tick();
            assert(!(own(0) == (int32_t)MODAL && own(1) == (int32_t)MODAL && br_env[0].note == step_note0));
        }
        assert(br_env[0].stage != BR_ENV_OFF && br_env[1].stage != BR_ENV_OFF);
        assert((own(0) == (int32_t)MODAL) + (own(1) == (int32_t)MODAL) == 1u);   /* one changed, one kept */
        kept = own(0) == (int32_t)MODAL ? 1u : 0u;
        step_half = br_start_half;                       /* the block the step's notes started in */
        ticks(6);
        assert(own(kept) == (int32_t)PARTICLES);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
            br_chord_voice_t *c = &br_chord_voice[v];
            if (c->part > 1u || c->pending || c->root == 255u || (int32_t)(c->due - step_half) < 0) continue;
            assert(c->model == (uint8_t)own(c->part));     /* the step's chord is one engine */
            ++checked;
        }
        assert(checked == 2u && br_chord_kills == kills);
        printf("two tracks moved together: track %u changed at its note, track %u kept PARTICLES for it; each chord one engine ok\n",
               2u - kept, kept + 1u);
    }
    model_lfo(0, 0u); model_lfo(1, 0u);
    stop_wait();

    printf("MODEL per note (%s) passed\n", BR_FX_GLOBAL_DELAY ? "global delay" : "a delay per track");
    return 0;
}
