/* Voice memory by need (owner, 8 Dec 2026): SPEECH, PARTICLES and STRING need 16 KB of working space, the
 * whole of a delay line, and play on a delay voice whose header lies in a piece that voices 0 and 1 own
 * (instrument_audio.c br_chord_bind_delay, br_chord_head_free, br_chord_own_pieces). First the pieces by
 * direct calls, then through the real app: PLAY, the sequencer, the audio callback. Built twice by
 * run_chord_voice_big.py: with the global delay (both products) and with a delay per track.
 * Host only; never touches hardware. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>
#if !BR_CHORD_VOICE
#error "requires chord voices"
#endif

static int32_t blk[2u * HALF_FRAMES];
static double energy;
static void tick(void)
{
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
    for (uint32_t i = 0; i < 2u * HALF_FRAMES; ++i) energy += (double)blk[i] * (double)blk[i];
}
static void ticks(uint32_t n) { while (n--) tick(); }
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
static void clear(void)
{
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        for (uint32_t i = 0; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
        br_part[p].sound.delay = 0u;
        br_part[p].length = 16u; br_part[p].revision += 2u;
    }
}
static void step(uint32_t p, uint32_t i, uint32_t root, uint32_t a, uint32_t b, uint32_t c)
{
    br_part[p].step[i] = BR_NOTE_STEP(root, 100);
    if (a) assert(br_step_chord_toggle(p, i, root + a) == BR_CHORD_ADDED);
    if (b) assert(br_step_chord_toggle(p, i, root + b) == BR_CHORD_ADDED);
    if (c) assert(br_step_chord_toggle(p, i, root + c) == BR_CHORD_ADDED);
    br_step_length_set(p, i, 0u, 4u * 16u);            /* four steps long */
    br_part[p].revision += 2u;
}
static uint32_t voices_of(uint32_t part, uint32_t *big)
{
    uint32_t n = 0;
    *big = 0u;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        if (br_chord_voice[v].part == part) { ++n; *big += br_chord_voice[v].head != 0u; }
    return n;
}
static uint32_t heads(void)
{
    uint32_t mask = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) if (br_chord_voice[v].head) mask |= 1u << br_chord_voice[v].head;
    return mask;
}
/* Every 16 KB voice has its whole line as working space and a piece no other voice uses as its header. */
static void check_big(void)
{
    uint32_t seen = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (!c->head) {
            if (v >= BR_CHORD_DELAY_VOICE && c->lend_delay != 255u)
                assert(c->header == (uint8_t *)br_delay_line[c->lend_delay] && c->arena == c->header + PLAITS_SPLIT_HEADER_BYTES);
            continue;
        }
        assert(v >= BR_CHORD_DELAY_VOICE && c->head <= 3u && c->lend_delay == v - BR_CHORD_DELAY_VOICE);
        assert(c->arena == (uint8_t *)br_delay_line[c->lend_delay] && c->header == br_chord_head_piece(c->head));
        assert(!(seen & (1u << c->head)));
        seen |= 1u << c->head;
        /* the piece's owner is idle while it is lent */
        if (c->part != 255u) assert(br_chord_voice[c->head == 2u ? 1u : 0u].part == 255u);
    }
}
/* Voices of `part` that still play with another engine than the track's. */
static uint32_t engines_behind(uint32_t part)
{
    uint32_t n = 0;
    int32_t engine = plaits_active_engine(br_dsp[part].plaits);
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        if (br_chord_voice[v].part == part && !br_chord_voice[v].pending)
            n += plaits_active_engine(br_chord_voice[v].header) != engine;
    return n;
}
static void start(void) { br_chord_voice_room = 7u; energy = 0.0; tap(BTN_PLAY); assert(br_playing); }
static void stop(void) { tap(BTN_PLAY); assert(!br_playing); ticks(400); }
static void stop_wait(void)                       /* until every voice is idle (3 s of quiet for some engines) */
{
    uint32_t busy = 1u;
    for (uint32_t t = 0; t < 4000u && busy; ++t) {
        tick(); busy = 0u;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) busy |= br_chord_voice[v].part != 255u;
    }
    assert(!busy);
}

int main(void)
{
    uint32_t wait, big, starts, refusals, kills, t;
    br_app_init();
    ticks(50);
    assert(sizeof br_delay_line[0] == 2u * BR_CHORD_ARENA_BYTES);     /* a line is exactly a 16 KB working space */
    assert(sizeof br_chord_arena0 >= PLAITS_SPLIT_HEADER_BYTES);       /* and voice 0's 8 KB holds a header */
    assert(br_chord_model_ok(0, 15u) == 2u && br_chord_model_ok(0, 18u) == 2u && br_chord_model_ok(0, 19u) == 2u);
    assert(br_chord_model_ok(0, 0u) == 1u && br_chord_model_ok(0, 13u) == 1u && br_chord_model_ok(0, 24u) == 0u);

    /* The pieces, by direct calls. Three delay voices take 16 KB: headers in voice 0's two pieces first, then
     * voice 1's; a fourth finds none. */
    sound(0, 15); sound(1, 13); sound(2, 0); clear(); ticks(20);
    br_playing = 1u;
    {
        br_chord_voice_t *a = &br_chord_voice[BR_CHORD_DELAY_VOICE + 1u], *b = a + 1, *c = a + 2;
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 1u, 0u, 1u, &wait) && wait == 2u && a->head == 1u);
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 2u, 0u, 1u, &wait) && b->head == 3u);
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 3u, 0u, 1u, &wait) && c->head == 2u);
        assert(!br_chord_bind_delay(BR_CHORD_DELAY_VOICE, 0u, 1u, &wait));        /* no header piece left */
        assert(!(br_fx_delay_lent & 1u));                                           /* and its line was not taken */
        check_big();
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 1u, 0u, 1u, &wait) && wait == 0u && a->head == 1u);   /* held: at once */
        /* Sounding 16 KB voices keep their pieces: voices 0 and 1 cannot start. */
        a->part = b->part = c->part = 0u;
        assert(!br_chord_bind(0u) && !br_chord_bind(1u));
        /* Voice 0 takes its pieces back from idle borrowers only; their lines serve 8 KB engines again. */
        b->part = 255u;
        assert(!br_chord_bind(0u));                                                /* a still sounds on header 0 */
        a->part = 255u;
        assert(br_chord_bind(0u) && !a->head && !b->head && c->head == 2u);
        assert(a->header == (uint8_t *)br_delay_line[1] && a->arena == a->header + PLAITS_SPLIT_HEADER_BYTES && a->model == 255u);
        assert(br_chord_voice[0].header == br_chord_header0 && br_chord_voice[0].arena == br_chord_arena0);
        check_big();
        /* A line held for 8 KB turns into 16 KB when asked, and back. */
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 1u, 0u, 1u, &wait) && wait == 0u && a->head == 1u);
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + 1u, 0u, 0u, &wait) && wait == 0u && !a->head &&
               a->header == (uint8_t *)br_delay_line[1]);
        c->part = 255u;
        br_playing = 0u; br_chord_voice_audit(BR_BLOCK); br_playing = 0u;          /* stop: every line goes back */
        assert(!br_fx_delay_lent && !heads());
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) assert(br_chord_voice[v].part == 255u);
    }
    printf("16 KB voices: three header pieces, lent only by idle owners and taken back from idle borrowers ok\n");

    /* Through the app: a four-note chord on each of the three engines plays its three extra notes, and is
     * louder than the note alone. */
    for (uint32_t i = 0; i < 3u; ++i) {
        static const uint8_t model[3] = {15u, 18u, 19u};
        static const char *const name[3] = {"SPEECH", "PARTICLES", "STRING"};
        double alone;
        sound(0, model[i]); clear(); step(0, 0, 60, 0, 0, 0); ticks(20);
        starts = br_chord_starts;
        start(); ticks(60); stop();
        assert(br_chord_starts == starts);
        alone = energy;
        clear(); step(0, 0, 60, 4, 7, 11); ticks(20);
        starts = br_chord_starts; refusals = br_chord_refusals;
        start();
        for (t = 0; t < 20u && br_chord_starts < starts + 3u; ++t) { tick(); check_big(); }
        assert(br_chord_starts == starts + 3u && voices_of(0, &big) == 3u && big == 3u && heads() == 0xeu);
        assert(br_chord_refusals == refusals);
        ticks(60 - t - 4u); stop();
        assert(energy > alone);
        /* SPEECH and PARTICLES voices wait out 3 s of quiet after their envelope ends before they are idle */
        for (t = 0; t < 4000u && voices_of(0, &big); ++t) tick();
        ticks(8);
        assert(!br_fx_delay_lent && !heads());
        printf("%s: a four-note chord plays on three 16 KB voices (energy %.3g against %.3g alone) ok\n", name[i], energy, alone);
    }

    /* A SPEECH chord again half a second later: its voices' envelopes have ended but they still wait out the
     * engine's quiet time. Nobody hears them, so the new chord takes them (no refusal, nothing stolen). */
    sound(0, 15); clear(); step(0, 0, 60, 4, 7, 11); step(0, 4, 62, 3, 7, 10); step(0, 8, 60, 4, 7, 11); step(0, 12, 62, 3, 7, 10);
    for (uint32_t i = 0; i < 16u; i += 4u) br_step_length_set(0, i, 0u, 16u);     /* one step long */
    ticks(20);
    starts = br_chord_starts; refusals = br_chord_refusals; kills = br_chord_steals;
    start();
    for (t = 0; t < 2000u && br_step_pos[0] < 14u; ++t) { tick(); check_big(); }
    assert(t < 2000u);
    printf("  four SPEECH chords in a bar: %u starts, %u refusals, %u steals\n", br_chord_starts - starts, br_chord_refusals - refusals, br_chord_steals - kills);
    assert(br_chord_starts == starts + 12u && br_chord_refusals == refusals);
    stop();
    for (t = 0; t < 4000u && voices_of(0, &big); ++t) tick();
    printf("a SPEECH chord every beat: each plays its three extra notes ok\n");

    /* Two SPEECH tracks ask for five: there are three header pieces, so three get voices, and by priority as
     * among 8 KB voices: each track's 2nd note, then T1's 3rd; T1's 4th gives way to T2's 2nd, T2's 3rd is
     * refused. */
    sound(0, 15); sound(1, 15); clear(); step(0, 0, 60, 4, 7, 11); step(1, 0, 48, 3, 7, 0); ticks(20);
    starts = br_chord_starts; refusals = br_chord_refusals;
    start(); ticks(14);
    check_big();
    {
        uint32_t ranks = 0;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
            if (br_chord_voice[v].part != 255u) { assert(br_chord_voice[v].head); ranks |= 1u << br_chord_voice[v].rank; }
        assert(ranks == ((1u << 0) | (1u << 1) | (1u << 3)));
    }
    assert(voices_of(0, &big) == 2u && voices_of(1, &big) == 1u);
    assert(br_chord_starts == starts + 3u && br_chord_refusals == refusals + 1u);
    stop();
    for (t = 0; t < 4000u && (voices_of(0, &big) || voices_of(1, &big)); ++t) tick();
    printf("two SPEECH tracks, five notes asked: three voices, by priority ok\n");

    /* A SPEECH track and an 8 KB track together: SPEECH's three on lines with voices 0 and 1's pieces, the
     * other track's two on the memory that is left (voice 2 from the tracks' halves, and a line). */
    sound(0, 15); sound(1, 13); sound(2, 0); clear(); step(0, 0, 60, 4, 7, 11); step(1, 0, 48, 3, 7, 0); ticks(20);
    starts = br_chord_starts; refusals = br_chord_refusals;
    start(); ticks(14);
    check_big();
    assert(voices_of(0, &big) == 3u && big == 3u);
    assert(voices_of(1, &big) == 2u && big == 0u && br_chord_voice[2].part == 1u);
    assert(br_chord_voice[0].part == 255u && br_chord_voice[1].part == 255u);
    assert(br_chord_starts == starts + 5u && br_chord_refusals == refusals);
    printf("SPEECH and WAVETABLE chords together: five voices, no refusal ok\n");

    /* The SPEECH track turns to an 8 KB engine under its sounding 16 KB voices: they play on. */
    kills = br_chord_kills;
    sound(0, 13); ticks(4);
    assert(voices_of(0, &big) == 3u && big == 3u && br_chord_kills == kills);
    /* And back to SPEECH under them: still 16 KB voices, still playing. */
    sound(0, 15); ticks(4);
    assert(voices_of(0, &big) == 3u && big == 3u && br_chord_kills == kills);
    /* The 8 KB track turns to SPEECH under its 8 KB voices. A note keeps the engine it started on (owner,
     * 8 Dec 2026), so a voice plays on with WAVETABLE in its 8 KB; only one that lives in this track's own
     * upper half stops, because the track's SPEECH voice now needs that half itself. */
    {
        uint32_t lent = 0u, left = 0u;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
            if (br_chord_voice[v].part == 1u) lent += br_chord_voice[v].lend_header == 1u || br_chord_voice[v].lend_arena == 1u;
        sound(1, 15); ticks(4);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
            if (br_chord_voice[v].part == 1u) {
                ++left;
                assert(br_chord_voice[v].model == 13u && plaits_active_engine(br_chord_voice[v].header) == 13);
                assert(br_chord_voice[v].lend_header != 1u && br_chord_voice[v].lend_arena != 1u);
            }
        assert(left == 2u - lent && br_chord_kills == kills + lent);
        printf("  track 2 to SPEECH under its two WAVETABLE voices: %u in its own half stopped, %u played on\n", lent, left);
    }
    check_big();
    stop();
    printf("engine changes under sounding voices: a voice keeps its engine; only one in the track's own half stops ok\n");

    /* Played notes on a POLY SPEECH track with the sequencer stopped: the first on the track's voice, the next
     * three on 16 KB voices, a fifth on the track's voice (no header piece left). */
    sound(0, 15); sound(1, 13); sound(2, 0); clear();
    br_part[0].sound.voice_mode = 2u; br_part[0].revision += 2u; ticks(20);
    br_chord_voice_room = 7u;
    starts = br_chord_starts;
    br_engine_note_on(0u, 48u, 100u); ticks(4);
    br_engine_note_on(0u, 55u, 100u); ticks(6);
    br_engine_note_on(0u, 60u, 100u); ticks(6);
    br_engine_note_on(0u, 64u, 100u); ticks(6);
    check_big();
    assert(br_chord_starts == starts + 3u && voices_of(0, &big) == 3u && big == 3u && br_live_count[0] == 4u);
    refusals = br_chord_refusals;
    br_engine_note_on(0u, 67u, 100u); ticks(6);
    assert(br_chord_refusals == refusals + 1u && voices_of(0, &big) == 3u && br_env[0].note == 67u);
    br_engine_note_off(0u, 67u); br_engine_note_off(0u, 64u); br_engine_note_off(0u, 60u);
    br_engine_note_off(0u, 55u); br_engine_note_off(0u, 48u);
    for (t = 0; t < 4000u && voices_of(0, &big); ++t) tick();
    assert(!voices_of(0, &big) && br_live_count[0] == 0u);
    ticks(8);
    assert(!br_fx_delay_lent && !heads());                                          /* stopped: lines and pieces back */
    printf("played SPEECH chord with the sequencer stopped: three notes on 16 KB voices, the fifth on the track's own ok\n");

#if BR_MODEL_MOD
    /* A track with MODEL modulation may become any engine: its notes play on 16 KB voices, and it lends
     * nothing. A slow square LFO at full depth holds the last engine (HI HAT), then the first (ANALOG VCF). */
    stop_wait();
    sound(0, 11); sound(1, 13); sound(2, 0); clear(); step(0, 0, 60, 4, 7, 11);
    br_step_length_set(0, 0, 0u, 12u * 16u);
    br_part[0].mod.lfo[0].wave = BR_WAVE_SQUARE; br_part[0].mod.lfo[0].rate = 0u;
    br_part[0].mod.lfo[0].depth = 127u; br_part[0].mod.lfo[0].target = BR_TARGET_MODEL;
    br_part[0].revision += 2u; ticks(20);
    assert(br_chord_model_ok(0, 11u) == 2u && br_chord_model_ok(1, 13u) == 1u && !br_chord_lender(0) && br_chord_lender(1));
    br_mod_state[0].phase[0] = 0u;
    starts = br_chord_starts; refusals = br_chord_refusals; kills = br_chord_kills;
    start();
    for (t = 0; t < 20u && br_chord_starts < starts + 3u; ++t) { br_mod_state[0].phase[0] = 0u; tick(); check_big(); }
    assert(br_chord_starts == starts + 3u && voices_of(0, &big) == 3u && big == 3u && br_chord_refusals == refusals);
    {
        int32_t engine = plaits_active_engine(br_dsp[0].plaits);
        assert(engine == (int32_t)BR_PLAITS_MODEL_COUNT - 1 && engines_behind(0) == 0u);
        /* The LFO turns over under the sounding chord: every note keeps the engine it started on (owner,
         * 8 Dec 2026; tests/test_model_per_note.c), the track's own voice and its three chord voices alike.
         * No voice stops, and none changes engine in the middle of its note. */
        for (t = 1; t <= 12u; ++t) {
            br_mod_state[0].phase[0] = 0x80000000u; tick(); check_big();
            assert(plaits_active_engine(br_dsp[0].plaits) == engine && engines_behind(0) == 0u);
            assert(br_model_next[0] == BR_FIRST_PLAITS);                /* what the next note takes */
        }
        assert(voices_of(0, &big) == 3u && big == 3u && br_chord_kills == kills);
        printf("  MODEL moved under the chord: the track's voice and its three voices kept their engine\n");
    }
    br_part[0].mod.lfo[0].target = BR_TARGET_OFF; br_part[0].mod.lfo[0].depth = 0u; br_part[0].revision += 2u;
    stop();
    printf("a track with MODEL modulation: three notes on 16 KB voices, each keeps the engine it started on ok\n");
#endif

    printf("voice memory by need (%s) passed\n", BR_FX_GLOBAL_DELAY ? "global delay" : "a delay per track");
    return 0;
}
