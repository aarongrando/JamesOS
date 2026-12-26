/* Chord voices (prototype, instrument_audio.c BR_CHORD_VOICE): while the sequencer runs, up to three extra
 * voices play the other notes of chord steps, shared by priority, with memory lent by the synth tracks.
 * Through the real app: PLAY, the sequencer, the audio callback. Host only; never touches hardware. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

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
    s.voice_mode = 1u;                                 /* mono: no whole-unit polyphony when stopped */
    br_part[part].sound = s; br_part[part].revision += 2u;
}
static void delay_send(uint32_t part, uint32_t send) { br_part[part].sound.delay = (uint8_t)send; br_part[part].revision += 2u; }
static void clear(void)
{
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        for (uint32_t i = 0; i < BR_STEPS; ++i) br_part[p].step[i] = 0u;
        br_part[p].length = 16u; br_part[p].revision += 2u;
    }
}
static void step(uint32_t p, uint32_t i, uint32_t root, uint32_t a, uint32_t b, uint32_t c)
{
    br_part[p].step[i] = BR_NOTE_STEP(root, 100);
    if (a) assert(br_step_chord_toggle(p, i, root + a) == BR_CHORD_ADDED);
    if (b) assert(br_step_chord_toggle(p, i, root + b) == BR_CHORD_ADDED);
    if (c) assert(br_step_chord_toggle(p, i, root + c) == BR_CHORD_ADDED);
    br_part[p].revision += 2u;
}
static uint32_t sounding(void)
{
    uint32_t n = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) n += br_chord_voice[v].part != 255u;
    return n;
}
static uint32_t voice_with(uint32_t part, uint32_t note)
{
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        if (br_chord_voice[v].part == part && br_chord_voice[v].note == note) return 1u;
    return 0u;
}
static void start(void) { br_chord_voice_room = 7u; energy = 0.0; tap(BTN_PLAY); assert(br_playing); }   /* the room the device foreground would give */
static void stop(void) { tap(BTN_PLAY); assert(!br_playing); ticks(400); }

/* Compare the segment mixer with single-sample progression, including
 * the last tick on either side of each stage boundary and signed rounding. */
static void check_chord_mix(void)
{
    const uint32_t step = 1u << 19;
    int16_t in[BR_BLOCK];
    int32_t row[BR_BLOCK], ref[BR_BLOCK];
    br_sound_t s = {.level = 117u, .sustain = 48u, .decay = 70u, .release = 80u};
    for (uint32_t stage = BR_ENV_ATTACK; stage <= BR_ENV_RELEASE; ++stage)
    for (uint32_t n = 1; n <= BR_BLOCK; n *= 2u)
    for (int edge = -1; edge <= 1; ++edge) {
        br_chord_voice_t c = {0};
        br_env_t *e = &c.env;
        br_env_start_state(e, 60u, 110u, &s, 1u);
        br_env_refresh(e, &s, 1u);
        e->stage = stage;
        e->attack_step = e->decay_step = e->release_step = step;
        if (stage == BR_ENV_ATTACK) e->pos = (32767u << 16) - n * step + edge;
        else e->pos = (stage == BR_ENV_DECAY ? e->decay_target : 0u) + n * step + edge;
        e->amp = stage == BR_ENV_SUSTAIN ? e->sustain : br_env_level(e->pos);
        br_env_t expected = *e;
        uint32_t gain = br_env_level_gain(e->velocity, s.level, 114u);
        for (uint32_t i = 0; i < BR_BLOCK; ++i) {
            in[i] = (int16_t)(i * 5327u + 32768u);
            ref[i] = row[i] = (int32_t)i - 98;
            if (i >= n) continue;
            br_env_advance(&expected);
            ref[i] += br_div16129_exact(((in[i] * (int32_t)expected.amp) >> 15) * (int32_t)gain);
        }
        br_chord_mix_samples(&c, &s, 114u, in, row, n);
        assert(!memcmp(row, ref, sizeof row));
        assert(!memcmp(e, &expected, sizeof expected));
    }
}

int main(void)
{
    uint32_t starts, refusals;
    check_chord_mix();
    br_app_init();
    ticks(50);
    sound(0, 8); sound(1, 13); sound(2, 0);            /* DUAL WAVE, WAVETABLE, ANALOG VCF: all three lend */
    ticks(20);

    /* No chord steps: nothing starts. */
    clear(); step(0, 0, 60, 0, 0, 0); step(0, 8, 64, 0, 0, 0);
    starts = br_chord_starts; refusals = br_chord_refusals;
    start(); ticks(60); stop();
    assert(br_chord_starts == starts && br_chord_refusals == refusals && !sounding());
    double plain = energy;
    printf("no chord steps: no voice starts ok\n");

    /* A four-note chord: three voices, the n-th extra note n blocks after the step. */
    clear(); step(0, 0, 60, 4, 7, 11);                 /* C4 E4 G4 B4 */
    starts = br_chord_starts;
    start();
    for (uint32_t t = 0; t < 12u && br_chord_starts < starts + 3u; ++t) {
        uint32_t before = br_chord_starts;
        tick();
        assert(br_chord_starts - before <= 1u);       /* cold starts take a block each */
    }
    assert(br_chord_starts == starts + 3u && voice_with(0, 64) && voice_with(0, 67) && voice_with(0, 71));
    {   /* the diagnostic 0xBE snapshot reports them */
        uint32_t w[BR_CHORD_DIAG_WORDS], n = 0;
        br_chord_voice_snapshot(w);
        assert(w[0] == 1u && w[1] == BR_CHORD_VOICES && w[3] == br_chord_starts && w[12] == 7u);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
            uint32_t part = (w[8u + v / 4u] >> (8u * (v & 3u))) & 255u, note = (w[10u + v / 4u] >> (8u * (v & 3u))) & 255u;
            if (part == 0u) { ++n; assert(note == 64u || note == 67u || note == 71u); }
        }
        assert(n == 3u);
    }
    ticks(56); stop();
    assert(!sounding() && energy > plain);
    printf("C maj7 on T1: E4 G4 B4 on the three voices, idle after stop ok (energy %.3g vs %.3g)\n", energy, plain);

    /* Two chords at once: priority T1 2nd, T2 2nd, T1 3rd, (T2 3rd), T1 4th. */
    clear(); step(0, 0, 60, 4, 7, 11); step(1, 0, 48, 3, 7, 0);   /* T1 C maj7, T2 C3 minor */
    start();
    ticks(8);
    ticks(4);                                          /* delay voices wait 3 blocks for their line */
    assert(voice_with(0, 64) && voice_with(1, 51) && voice_with(0, 67) && voice_with(0, 71) && voice_with(1, 55));
    printf("T1 C maj7 + T2 C minor together: all five extra notes sound (two in unused delay lines) ok\n");
    ticks(50); stop();

    /* An idle voice keeps its built state in the memory a track lent it. When that track switches to STRING
     * (16 KB working space) between chords, the state is void: the voice is rebuilt before its next note. */
    clear(); step(0, 0, 60, 4, 7, 11);
    start(); ticks(12);
    assert(sounding() == 3u && br_chord_voice[1].lend_arena == 0u &&
           br_chord_voice[2].lend_header == 1u && br_chord_voice[2].lend_arena == 2u);
    ticks(50); stop();
    assert(!sounding() && br_chord_voice[1].model != 255u && br_chord_voice[2].model != 255u);
    sound(1, 19); ticks(3);                            /* T2 lent voice 2 its fixed state's memory */
    assert(br_chord_voice[2].model == 255u && br_chord_voice[2].lend_header == 255u && br_chord_voice[2].lend_arena == 255u);
    assert(br_chord_voice[1].model != 255u && br_chord_voice[1].lend_arena == 0u);   /* T1 still lends: untouched */
    sound(1, 13); ticks(3);
    starts = br_chord_starts;
    start(); ticks(12);
    assert(br_chord_starts == starts + 3u && voice_with(0, 64) && voice_with(0, 67) && voice_with(0, 71));
    ticks(50); stop();
    assert(!sounding() && br_chord_voice[2].model != 255u && br_chord_voice[2].lend_header == 1u);
    printf("lender T2 to STRING and back between chords: its idle borrower rebuilt ok\n");

    /* One idle voice's lender is taken by another voice: T1 goes to SPEECH, so voice 1 moves to T2's
     * memory, where idle voice 2 still had its fixed state. Voice 2 is rebuilt before its next note. */
    sound(0, 15); ticks(3);
    assert(br_chord_voice[1].model == 255u && br_chord_voice[1].lend_arena == 255u);   /* its lender T1 is gone */
    assert(br_chord_voice[2].model != 255u && br_chord_voice[2].lend_header == 1u);
    clear(); step(1, 0, 48, 3, 7, 0);                  /* T2 C3 minor: voices 0 and 1 */
    start(); ticks(12);
    assert(voice_with(1, 51) && voice_with(1, 55) && br_chord_voice[1].part == 1u && br_chord_voice[1].lend_arena == 1u);
    assert(br_chord_voice[2].model == 255u && br_chord_voice[2].lend_header == 255u && br_chord_voice[2].lend_arena == 255u);
    ticks(50); stop();
    sound(0, 8); ticks(20);
    printf("voice 1 takes the memory idle voice 2 was built in: voice 2 rebuilt ok\n");

    /* A stolen voice plays its release on until its new note starts. No load room here, so the second
     * chord takes the first chord's releasing voices; its 4th note waits three blocks for its start. */
    br_part[0].sound.release = 100u; br_part[0].revision += 2u; ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11); step(0, 1, 62, 3, 7, 10);
    start(); ticks(12);
    assert(sounding() == 3u);
    br_chord_voice_room = 0u;
    {
        uint32_t steals = br_chord_steals, t, amp;
        br_chord_voice_t *c = 0;
        for (t = 0; t < 40u && br_chord_steals == steals; ++t) tick();
        assert(br_chord_steals == steals + 3u);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
            if (br_chord_voice[v].part == 0u && br_chord_voice[v].note == 72u) c = &br_chord_voice[v];
        assert(c && c->pending && c->env.stage == BR_ENV_RELEASE && c->env.amp > 0);
        amp = (uint32_t)c->env.amp;
        tick();
        assert(c->pending && c->env.stage == BR_ENV_RELEASE && (uint32_t)c->env.amp < amp);   /* still fading */
        ticks(4);
        assert(!c->pending && c->part == 0u && c->note == 72u && c->env.stage != BR_ENV_OFF);
    }
    ticks(40); stop();
    sound(0, 8); ticks(20);
    printf("stolen voice: its release plays on until the new note starts ok\n");

    /* Starts queue for a block of their own only when cold by the tracks' own rule (plaits_quiet_long):
     * voices that played a second ago all start within two blocks; after a six-second rest they queue. */
    clear();
    for (uint32_t p = 0; p < BR_PARTS; ++p) { br_part[p].length = 64u; br_part[p].revision += 2u; }
    step(0, 0, 60, 4, 7, 0); step(1, 0, 48, 3, 7, 0);
    step(0, 8, 62, 3, 9, 0); step(1, 8, 50, 4, 7, 0);
    step(0, 56, 70, 3, 7, 0); step(1, 56, 46, 4, 7, 0);
    start();
    {
        uint32_t t;
        for (t = 0; t < 400u && !voice_with(0, 65); ++t) { br_chord_voice_room = 7u; tick(); }
        assert(voice_with(0, 65));                     /* step 8 fired in this block */
        starts = br_chord_starts; ticks(2);
        assert(br_chord_starts == starts + 4u);
        for (t = 0; t < 1400u && !voice_with(0, 73); ++t) { br_chord_voice_room = 7u; tick(); }
        assert(voice_with(0, 73));                     /* step 56, six seconds later */
        starts = br_chord_starts; ticks(2);
        assert(br_chord_starts <= starts + 2u);
        ticks(6);
        assert(br_chord_starts == starts + 4u);
    }
    ticks(40); stop();
    printf("warm voices start within two blocks, cold ones take a block each ok\n");

    /* A step that ends before its chord voices have started: they still play, for the step's length. */
    clear(); step(0, 0, 60, 4, 7, 11);
    br_seq_synth_length[0][0] = 1u;                    /* 1/16 of a step, about 1.3 blocks */
    starts = br_chord_starts;
    start(); ticks(12);
    assert(br_chord_starts == starts + 3u);
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        assert(br_chord_voice[v].part == 255u || br_chord_voice[v].env.stage == BR_ENV_RELEASE ||
               br_chord_voice[v].env.stage == BR_ENV_OFF);
    ticks(50); stop();
    br_seq_synth_length[0][0] = 0u;
    printf("a step shorter than the wait: its chord notes play and end ok\n");

    /* Fewer lenders, fewer voices: only T1 lends (T2, T3 on SPEECH), so voices 0 and 1 only. */
    sound(1, 15); sound(2, 15); ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11);
    starts = br_chord_starts; refusals = br_chord_refusals;
    start(); ticks(12);
    assert(br_chord_starts == starts + 3u && voice_with(0, 64) && voice_with(0, 67) && voice_with(0, 71));
    assert(br_chord_refusals == refusals && br_chord_voice[2].part == 255u);
    ticks(50); stop();
    printf("one lending track: voices 0 and 1, and the 4th note in an unused delay line ok\n");

    /* A lender switches to SPEECH under its borrowing voices: they stop before it renders. */
    sound(1, 13); sound(2, 0); ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11);
    start(); ticks(8);
    assert(sounding() == 3u && br_chord_voice[2].part == 0u);
    uint32_t kills = br_chord_kills;
    sound(2, 15);                                      /* T3 (lends to voices 1 or 2) becomes SPEECH */
    ticks(2);
    assert(br_chord_kills > kills && sounding() < 3u);
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        assert(br_chord_voice[v].part == 255u || (br_chord_voice[v].lend_header != 2u && br_chord_voice[v].lend_arena != 2u));
    ticks(50); stop();
    printf("lender T3 to SPEECH mid-note: its borrowers stopped first ok\n");

#if BR_FX_GLOBAL_DELAY
    /* All tracks share the delay in line 0; the other lines play nothing, whatever the sends. So with every
     * delay up a 4th note takes one of those, and the shared delay plays on. */
    sound(1, 15); sound(2, 15);
    delay_send(0, 40); delay_send(1, 40); delay_send(2, 40); delay_send(3, 40);
    ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11);
    start(); ticks(12);
    assert(voice_with(0, 64) && voice_with(0, 67) && voice_with(0, 71));
    assert(br_chord_voice[BR_CHORD_DELAY_VOICE + 1u].part == 0u && !br_chord_voice[BR_CHORD_DELAY_VOICE + 1u].delay_in_use);
    assert(br_fx_delay_lent == 1u << 1);
    ticks(100);
    {
        uint32_t echo = 0u;
        for (uint32_t i = 0; i < BR_FX_DELAY_SAMPLES; ++i) echo |= br_delay_line[0][i] != 0;
        assert(echo && br_gd_state.delay_ring && !(br_fx_delay_lent & 1u));
    }
    stop();
    assert(!br_fx_delay_lent);
    for (uint32_t i = 0; i < BR_FX_DELAY_SAMPLES; ++i) assert(br_delay_line[1][i] == 0);
    printf("every send up: the 4th note takes an unused line, the shared delay plays on ok\n");

    /* The shared delay gives way only when no other memory is left: six notes take voices 0 and 1 and lines
     * 1 to 3, then line 0. It comes back while the sequencer still runs. */
    sound(1, 13); delay_send(1, 40); ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11); step(1, 0, 48, 3, 7, 10);
    refusals = br_chord_refusals;
    start(); ticks(14);
    assert(sounding() == 6u && br_chord_refusals == refusals && br_chord_voice[2].part == 255u);
    assert(br_fx_delay_lent == 15u && br_chord_voice[BR_CHORD_DELAY_VOICE].delay_in_use);
    for (uint32_t q = 1u; q < BR_PARTS; ++q) assert(!br_chord_voice[BR_CHORD_DELAY_VOICE + q].delay_in_use);
    { uint32_t t; for (t = 0; t < 1000u && (br_fx_delay_lent & 1u); ++t) tick(); }
    assert(br_playing && !(br_fx_delay_lent & 1u));
    stop();
    assert(!br_fx_delay_lent);
    printf("six notes with every send up: the shared delay's line goes last and comes back ok\n");
#else
    /* Playing delays give way before notes, T3's first; the drums' never. Only voices 0 and 1 have memory
     * that changes no sound here (T2, T3 on SPEECH lend nothing), and every delay plays. */
    sound(1, 15); sound(2, 15);
    delay_send(0, 40); delay_send(1, 40); delay_send(2, 40); delay_send(3, 40);
    ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11);
    start(); ticks(12);
    assert(voice_with(0, 64) && voice_with(0, 67) && voice_with(0, 71));
    assert(br_chord_voice[BR_CHORD_DELAY_VOICE + 2u].part == 0u && (br_fx_delay_lent & (1u << 2)));
    assert(!(br_fx_delay_lent & ~(1u << 2)));
    printf("every delay playing: the 4th note takes T3's delay line, no other ok\n");
    stop();                                            /* the voice ends: T3's line comes back, zeroed */
    assert(!br_fx_delay_lent);
    for (uint32_t i = 0; i < BR_FX_DELAY_SAMPLES; ++i) assert(br_delay_line[2][i] == 0);
    printf("after the chord: T3's line returned and zeroed ok\n");
#endif

    /* An unused delay line stays lent between chords while the sequencer runs; stop returns it. */
    delay_send(0, 0); delay_send(1, 0); delay_send(2, 0); delay_send(3, 0);
    ticks(20);
    clear(); step(0, 0, 60, 4, 7, 11); step(0, 4, 62, 3, 7, 10);
    start(); ticks(60);
    assert(br_fx_delay_lent);
    tap(BTN_PLAY); ticks(400);
    assert(!br_fx_delay_lent);
    printf("unused delay lines held between chords, all returned at stop ok\n");

    /* Punch and the lent delay lines: tests/test_punch_chord_voice.c. */
    sound(1, 13); sound(2, 0); ticks(20);

    /* No load room: no new voices. */
    sound(2, 0); ticks(20);
    starts = br_chord_starts; refusals = br_chord_refusals;
    br_chord_voice_room = 0u; energy = 0.0; tap(BTN_PLAY); assert(br_playing); ticks(60); stop();
    assert(br_chord_starts == starts && br_chord_refusals > refusals);
    br_chord_voice_room = 3u;
    printf("no load room: refused ok\n");

    /* SPEECH on the chord's own track: its notes play on 16 KB voices, each the whole of a delay line with
     * its header in a piece of voices 0 and 1 (more in tests/test_chord_voice_big.c). */
    sound(0, 15); ticks(20);
    starts = br_chord_starts;
    start();
    for (uint32_t t = 0; t < 20u && br_chord_starts < starts + 3u; ++t) tick();
    {
        uint32_t count = 0, heads = 0;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
            br_chord_voice_t *c = &br_chord_voice[v];
            if (c->part != 0u) continue;
            assert(v >= BR_CHORD_DELAY_VOICE && c->head && c->lend_delay == v - BR_CHORD_DELAY_VOICE);
            assert(c->arena == (uint8_t *)br_delay_line[c->lend_delay] && c->header == br_chord_head_piece(c->head));
            heads |= 1u << c->head; ++count;
        }
        assert(br_chord_starts == starts + 3u && count == 3u && heads == 0xeu);
    }
    ticks(40); stop();
    printf("SPEECH on T1: three notes on 16 KB voices ok\n");

    /* Live notes on a POLY track while the transport plays (owner, 28 Nov 2026: polyphony follows the track's
     * POLY setting while playing): the first held note takes the track's voice, each further pitch a chord voice of
     * its own, each ends with its own note-off. A MONO track keeps the newest note only. */
    clear(); sound(0, 0); sound(1, 0); sound(2, 0); ticks(20);
    br_part[1].sound.voice_mode = 2u; br_part[1].revision += 2u; ticks(5);      /* T2 POLY */
    start(); ticks(20);
    br_engine_note_on(1u, 60u, 100u); ticks(4);
    br_engine_note_on(1u, 64u, 100u); ticks(4);
    br_engine_note_on(1u, 67u, 100u); ticks(12);
    assert(br_live_count[1] == 3u && voice_with(1u, 64u) && voice_with(1u, 67u));
    assert(br_seq_note[1] == 255u);                                              /* (no step: the sequence is empty) */
    br_engine_note_off(1u, 64u); ticks(4);
    { uint32_t v, releasing = 0u;
      for (v = 0u; v < BR_CHORD_VOICES; ++v) if (br_chord_voice[v].part == 1u && br_chord_voice[v].note == 64u) releasing += br_chord_voice[v].env.stage == BR_ENV_RELEASE;
      assert(releasing == 1u); }
    assert(br_live_count[1] == 2u && voice_with(1u, 67u));
    br_engine_note_off(1u, 60u); ticks(4);                                       /* the track's own note ends: 67 sounds on */
    assert(br_live_count[1] == 1u && voice_with(1u, 67u));
    br_engine_note_off(1u, 67u); ticks(60);
    assert(br_live_count[1] == 0u);
    /* The sequencer plays the track (owner, 5 Dec 2026): its own voice is the sequence's, so every held pitch,
     * the first too, gets a chord voice, and the steps neither cut the held notes nor are cut by them. A held
     * note of a step's own pitch outlasts the step. */
    stop(); clear();
    for (uint32_t i = 0; i < 16u; i += 2u) step(1, i, 48, 0, 0, 0);
    ticks(20);
    start(); ticks(40);
    assert(br_seq_sounded & 2u);
    br_engine_note_on(1u, 60u, 100u); ticks(4);
    br_engine_note_on(1u, 64u, 100u); ticks(4);
    br_engine_note_on(1u, 48u, 100u); ticks(12);
    assert(br_live_count[1] == 3u && voice_with(1u, 60u) && voice_with(1u, 64u) && voice_with(1u, 48u));
    ticks(600);                                                                  /* several steps pass */
    { uint32_t v, held = 0u;
      for (v = 0u; v < BR_CHORD_VOICES; ++v)
          held += br_chord_voice[v].part == 1u && !br_chord_voice[v].pending && br_chord_voice[v].env.stage != BR_ENV_OFF &&
                  br_chord_voice[v].env.stage != BR_ENV_RELEASE;
      assert(held == 3u); }
    br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u); br_engine_note_off(1u, 48u); ticks(60);
    assert(br_live_count[1] == 0u);
    printf("held notes over a playing sequence: a chord voice each, the first too ok\n");
    /* MONO: no chord voice */
    br_part[1].sound.voice_mode = 1u; br_part[1].revision += 2u; ticks(5);
    starts = br_chord_starts;
    br_engine_note_on(1u, 60u, 100u); ticks(4); br_engine_note_on(1u, 64u, 100u); ticks(12);
    assert(br_chord_starts == starts && !voice_with(1u, 64u));
    br_engine_note_off(1u, 64u); br_engine_note_off(1u, 60u); ticks(20);
    stop();
    printf("live notes on a POLY track while playing: one chord voice each ok\n");
    /* New voices come in one a block, and each is checked against the load room when its block comes, not
     * only when it was asked for (7 Dec 2026, on the SMK-37 Pro: a shared START gave out six voices within
     * 20 ms on a reading taken while the unit was idle, and it overran for as long as they were held). */
    clear(); sound(0, 0); sound(1, 0); sound(2, 0); ticks(20);
    br_part[1].sound.voice_mode = 2u; br_part[1].revision += 2u; ticks(5);       /* T2 POLY */
    start(); ticks(20);
    /* Once, so the voices are built and warm: cold starts have always taken a block each. */
    br_engine_note_on(1u, 60u, 100u); br_engine_note_on(1u, 64u, 100u);
    br_engine_note_on(1u, 67u, 100u); br_engine_note_on(1u, 71u, 100u);
    br_chord_voice_room = 7u; ticks(12);
    assert(voice_with(1u, 64u) && voice_with(1u, 67u) && voice_with(1u, 71u));
    br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u); br_engine_note_off(1u, 67u); br_engine_note_off(1u, 71u);
    { uint32_t t; for (t = 0; t < 400u && sounding(); ++t) { br_chord_voice_room = 7u; tick(); } assert(!sounding()); }
    br_part[1].sound.release = 100u; br_part[1].revision += 2u; ticks(5);        /* a long release, for the fade test below */
    starts = br_chord_starts;
    br_engine_note_on(1u, 60u, 100u); br_engine_note_on(1u, 64u, 100u);
    br_engine_note_on(1u, 67u, 100u); br_engine_note_on(1u, 71u, 100u);          /* a chord, all in one block */
    {
        uint32_t t, most = 0u;
        for (t = 0; t < 12u && br_chord_starts < starts + 3u; ++t) {
            uint32_t before = br_chord_starts;
            br_chord_voice_room = 7u; tick();
            if (br_chord_starts - before > most) most = br_chord_starts - before;
        }
        if (br_chord_starts != starts + 3u || most != 1u) fprintf(stderr, "a chord at once: %u started, %u in one block\n", br_chord_starts - starts, most);
        assert(br_chord_starts == starts + 3u && most == 1u);
        assert(voice_with(1u, 64u) && voice_with(1u, 67u) && voice_with(1u, 71u));
    }
    printf("a played chord: its new voices start one a block ok\n");

    /* The way out. The room word carries the count of blocks that overran; when it moves, one chord voice
     * goes: a releasing one first, faded out within the block; then one at a time, with blocks between; and
     * none while the count stands still. */
    br_engine_note_off(1u, 71u); ticks(3);                                       /* 71 is releasing now: not the oldest voice */
    assert(sounding() == 3u);
    {
        br_chord_voice_t *c = 0;
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) if (br_chord_voice[v].part == 1u && br_chord_voice[v].note == 71u) c = &br_chord_voice[v];
        assert(c && c->env.stage == BR_ENV_RELEASE && c->env.velocity_gain_q15 > 0u);
        br_chord_voice_room = BR_CHORD_ROOM(0u, 1u, 0u); tick();
        assert(c->part == 255u && c->env.stage == BR_ENV_OFF && !c->shed);
        assert(c->env.velocity_gain_q15 == 0u && !c->env.velocity_gain_ramp_left);   /* its gain ran down to nothing */
    }
    assert(sounding() == 2u && !voice_with(1u, 71u) && voice_with(1u, 64u) && voice_with(1u, 67u));
    /* The block 71 faded in ran over too (a fading voice still renders), and so did the next: the same
     * overload. Counted in the wait, they let no other voice go. */
    br_chord_voice_room = BR_CHORD_ROOM(0u, 2u, 0u); tick();
    br_chord_voice_room = BR_CHORD_ROOM(0u, 3u, 0u); tick();
    { uint32_t t; for (t = 0; t < 24u; ++t) { br_chord_voice_room = BR_CHORD_ROOM(0u, 3u, 0u); tick(); assert(sounding() == 2u); } }
    /* An overload that goes on: the count moves in every block. One voice goes now, the next only
     * BR_CHORD_SHED_WAIT blocks later, at the first block after the wait. */
    { uint32_t t, count = 4u;
      br_chord_voice_room = BR_CHORD_ROOM(0u, count, 0u); tick();
      assert(sounding() == 1u);
      for (t = 0; t < BR_CHORD_SHED_WAIT; ++t) { br_chord_voice_room = BR_CHORD_ROOM(0u, ++count, 0u); tick(); assert(sounding() == 1u); }
      br_chord_voice_room = BR_CHORD_ROOM(0u, ++count, 0u); tick();
      assert(sounding() == 0u);
      br_chord_voice_room = BR_CHORD_ROOM(0u, 2u, 0u); ticks(20); }
    br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u); br_engine_note_off(1u, 67u); br_engine_note_off(1u, 71u);
    br_chord_voice_room = BR_CHORD_ROOM(7u, 2u, 0u); ticks(200);
    assert(br_live_count[1] == 0u);
    printf("a block ran over: chord voices go one at a time, a releasing one first, faded ok\n");
    br_part[1].sound.release = 10u; br_part[1].revision += 2u;                    /* no tails left to take a voice from */
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = BR_CHORD_ROOM(7u, 2u, 0u); tick(); } assert(!sounding()); }

    /* A voice that only rings on unheard (its envelope is done, its engine not yet quiet) goes before a
     * held one, at once: NOISE rings for seconds. */
    sound(1, 17); br_part[1].sound.voice_mode = 2u; br_part[1].sound.release = 5u; br_part[1].revision += 2u; ticks(20);
    br_engine_note_on(1u, 50u, 100u); br_chord_voice_room = BR_CHORD_ROOM(7u, 2u, 0u); ticks(3);
    br_engine_note_on(1u, 60u, 100u); br_engine_note_on(1u, 64u, 100u); br_chord_voice_room = BR_CHORD_ROOM(7u, 2u, 0u); ticks(12);
    assert(voice_with(1u, 60u) && voice_with(1u, 64u));
    br_engine_note_off(1u, 60u);
    { uint32_t t, off = 0u;
      for (t = 0; t < 400u && !off; ++t) {
          br_chord_voice_room = BR_CHORD_ROOM(7u, 2u, 0u); tick();
          for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) off |= br_chord_voice[v].part == 1u && br_chord_voice[v].note == 60u && br_chord_voice[v].env.stage == BR_ENV_OFF;
      }
      assert(off && voice_with(1u, 60u) && voice_with(1u, 64u)); }                /* 60: envelope done, still rendering */
    br_chord_voice_room = BR_CHORD_ROOM(7u, 3u, 0u); tick();
    assert(!voice_with(1u, 60u) && voice_with(1u, 64u));                         /* the unheard one went, the held one plays */
    br_engine_note_off(1u, 64u); br_engine_note_off(1u, 50u);
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = BR_CHORD_ROOM(7u, 3u, 0u); tick(); } assert(!sounding()); }
    sound(1, 0); br_part[1].sound.voice_mode = 2u; br_part[1].sound.release = 10u; br_part[1].revision += 2u; ticks(20);
    printf("a block ran over: a voice ringing on unheard goes before a held one ok\n");

    /* A voice that has just started is not in the load reading yet: it counts against the room. With room
     * for one, a second note the block after the first voice's start is not let in; later it is. */
    br_engine_note_on(1u, 60u, 100u); br_chord_voice_room = 1u; ticks(3);
    starts = br_chord_starts;
    br_engine_note_on(1u, 64u, 100u); br_chord_voice_room = 1u; tick(); br_chord_voice_room = 1u; tick();
    assert(br_chord_starts == starts + 1u && voice_with(1u, 64u));
    br_engine_note_on(1u, 67u, 100u); br_chord_voice_room = 1u; tick(); br_chord_voice_room = 1u; tick();
    assert(br_chord_starts == starts + 1u && !voice_with(1u, 67u));              /* the reading cannot hold 64 yet */
    br_engine_note_off(1u, 67u); br_chord_voice_room = 1u; ticks(6);
    br_engine_note_on(1u, 67u, 100u); br_chord_voice_room = 1u; tick(); br_chord_voice_room = 1u; ticks(3);
    assert(br_chord_starts == starts + 2u && voice_with(1u, 67u));
    br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u); br_engine_note_off(1u, 67u);
    br_chord_voice_room = 7u; ticks(200);
    /* So does one still waiting for its start: of two notes struck together with room for one, the second
     * is not given a voice to wait on; it plays on the track's own voice at once. */
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = 7u; tick(); } assert(!sounding()); }
    br_engine_note_on(1u, 50u, 100u); br_chord_voice_room = 1u; ticks(4);
    br_engine_note_on(1u, 60u, 100u); br_engine_note_on(1u, 64u, 100u); br_chord_voice_room = 1u; br_take_events();
    assert(voice_with(1u, 60u) && !voice_with(1u, 64u) && !(br_live_notes[1][br_live_count[1] - 1u].velocity & 0x80u));
    br_engine_note_off(1u, 50u); br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u);
    br_chord_voice_room = 7u; ticks(200);
    assert(br_live_count[1] == 0u);
    printf("a voice just started, or waiting, counts against the room ok\n");

    /* A reading that stops arriving (the stamp stands still) lets no more voices in than it has room for,
     * however long it stands: a started voice is in a reading only when a new one has come. */
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = 7u; tick(); } assert(!sounding()); }
    starts = br_chord_starts;
    br_chord_voice_room = BR_CHORD_ROOM(2u, 3u, 0x8001u);
    br_engine_note_on(1u, 50u, 100u); ticks(4);
    for (uint32_t i = 0; i < 5u; ++i) { br_engine_note_on(1u, 60u + 3u * i, 100u); ticks(4); }
    assert(br_chord_starts == starts + 2u);
    br_chord_voice_room = BR_CHORD_ROOM(2u, 3u, 0x8002u); ticks(4);              /* a new reading, room for two still */
    br_engine_note_on(1u, 80u, 100u); ticks(4);
    assert(br_chord_starts == starts + 3u && voice_with(1u, 80u));
    br_engine_note_off(1u, 50u); br_engine_note_off(1u, 80u);
    for (uint32_t i = 0; i < 5u; ++i) br_engine_note_off(1u, 60u + 3u * i);
    br_chord_voice_room = 7u; ticks(200);
    assert(br_live_count[1] == 0u);
    printf("a reading that stands still: no more voices than its room ok\n");

    /* A played note whose voice is given up for want of room plays on the track's own voice, as it would
     * have with no room when struck: no key is silent. Its note-off ends it. */
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = 7u; tick(); } assert(!sounding()); }
    br_engine_note_on(1u, 50u, 100u); br_chord_voice_room = 7u; ticks(4);        /* the track's own note */
    starts = br_chord_starts; refusals = br_chord_refusals;
    br_engine_note_on(1u, 62u, 100u); br_chord_voice_room = 7u; br_take_events();   /* asked with room for seven */
    assert(voice_with(1u, 62u) && (br_live_notes[1][br_live_count[1] - 1u].velocity & 0x80u));
    br_chord_voice_room = 0u; ticks(14);                                          /* and none from the next block */
    assert(br_chord_starts == starts && br_chord_refusals == refusals + 1u && !voice_with(1u, 62u));
    assert(br_live_count[1] == 2u && br_live_notes[1][1].note == 62u && !(br_live_notes[1][1].velocity & 0x80u));
    assert(br_env[1].note == 62u && br_env[1].stage != BR_ENV_OFF);              /* the track's voice plays it */
    br_engine_note_off(1u, 62u); br_engine_note_off(1u, 50u); br_chord_voice_room = 7u; ticks(200); stop();
    assert(br_live_count[1] == 0u);
    printf("a played note given up for want of room plays on the track's own voice ok\n");

    /* 1.1: the same with an MPE note. The channel that played it goes to the track's own voice with it, so its
     * bend, pressure and slide still reach the note (tag 256 + channel * 128 + note, midi_mpe.h). */
    { uint32_t t; for (t = 0; t < 4000u && sounding(); ++t) { br_chord_voice_room = 7u; tick(); } assert(!sounding()); }
    start();
    br_engine_note_on_tagged(1u, 50u, 100u, 256u + 2u * 128u + 50u); br_chord_voice_room = 7u; ticks(4);   /* channel 2 */
    assert(br_mpe_track_channel[1] == 2u);
    br_engine_note_on_tagged(1u, 62u, 100u, 256u + 4u * 128u + 62u); br_chord_voice_room = 7u; br_take_events();   /* channel 4 */
    assert(voice_with(1u, 62u) && br_mpe_track_channel[1] == 2u);
    { uint32_t v, channel = 99u;
      for (v = 0u; v < BR_CHORD_VOICES; ++v)
          if (br_chord_voice[v].part == 1u && br_chord_voice[v].note == 62u) channel = br_chord_voice[v].channel;
      assert(channel == 4u); }
    br_chord_voice_room = 0u; ticks(14);
    assert(!voice_with(1u, 62u) && br_env[1].note == 62u && br_env[1].stage != BR_ENV_OFF);
    assert(br_mpe_track_channel[1] == 4u);                                        /* its channel came with it */
    br_engine_note_off_tagged(1u, 62u, 256u + 4u * 128u + 62u); br_engine_note_off_tagged(1u, 50u, 256u + 2u * 128u + 50u);
    br_chord_voice_room = 7u; ticks(200); stop();
    assert(br_live_count[1] == 0u);
    printf("an MPE note given up for want of room keeps its channel on the track's own voice ok\n");

    /* A shared start: a chord in the pattern on T1 and a played chord on T2 in the same block, asked for
     * while the unit is idle (room for seven). The load they bring allows two; the reading shows a voice two
     * blocks after its start. Two start; the others wait and are given up, none is left waiting. */
    clear(); step(0, 0, 60, 4, 7, 11); ticks(20);
    {
        uint32_t t, history[40], refused;
        starts = br_chord_starts; refused = br_chord_refusals;
        br_chord_voice_room = 7u; energy = 0.0;
        fm1_in.buttons |= 1u << BTN_PLAY; host_pressed |= 1u << BTN_PLAY;
        br_engine_note_on(1u, 60u, 100u); br_engine_note_on(1u, 64u, 100u);
        br_engine_note_on(1u, 67u, 100u); br_engine_note_on(1u, 71u, 100u);
        tick(); fm1_in.buttons &= ~(1u << BTN_PLAY); host_released |= 1u << BTN_PLAY;
        assert(br_playing);
        history[0] = br_chord_starts - starts;
        for (t = 1; t < 40u; ++t) {
            uint32_t seen = t >= 2u ? history[t - 2u] : 0u;
            br_chord_voice_room = seen >= 2u ? 0u : 2u - seen;
            tick(); history[t] = br_chord_starts - starts;
        }
        if (history[39] != 2u) fprintf(stderr, "a shared start: %u voices started, %u refused\n", history[39], br_chord_refusals - refused);
        assert(history[39] == 2u);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) assert(!br_chord_voice[v].pending);
        assert(br_chord_refusals > refused);
    }
    br_engine_note_off(1u, 60u); br_engine_note_off(1u, 64u); br_engine_note_off(1u, 67u); br_engine_note_off(1u, 71u);
    br_chord_voice_room = 7u; ticks(60); stop();
    printf("a shared start: voices come in as the load reading allows ok\n");

    /* A played note let go and struck again while its first chord voice still waits for room: when that first
     * voice is given up, its note was already let go, so nothing goes to the track's own voice. The second
     * strike keeps the voice it took (a releasing one, which starts whatever the room), and its note-off ends
     * it. Before the fix the give-up handed the second strike's note to the track's voice by pitch, its
     * note-off reached only that voice, and the chord voice sounded on with no key down. Both ways a second
     * strike comes: a key up and down, and a MIDI double strike with no note-off between (the ledger ends the
     * first itself). Every gap the first voice can still be waiting for. */
    for (uint32_t midi = 0u; midi < 2u; ++midi)
        for (uint32_t gap = 2u; gap <= BR_CHORD_FRESH_WAIT + 4u; ++gap) {
            uint32_t held = 0u;
            br_app_init(); br_chord_voice_room = 7u; ticks(50);
            for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
            sound(0, 8); sound(1, 0); sound(2, 0); ticks(20);
            clear();
            br_part[1].sound.voice_mode = 2u; br_part[1].sound.release = 100u; br_part[1].sound.sustain = 100u;
            br_part[1].revision += 2u; ticks(5);
            tap(BTN_PLAY); ticks(20);
            br_engine_note_on(1u, 50u, 100u); ticks(4);                    /* the track's own note */
            br_engine_note_on(1u, 70u, 100u); ticks(12);                   /* a chord voice ... */
            br_engine_note_off(1u, 70u); ticks(3);                         /* ... now releasing */
            if (midi) br_midi(0x91u, 62u, 100u); else br_engine_note_on(1u, 62u, 100u);
            tick(); br_chord_voice_room = 0u;                              /* the first strike's voice waits */
            if (midi) { ticks(gap - 1u); br_midi(0x91u, 62u, 100u); tick(); }
            else { ticks(gap - 2u); br_engine_note_off(1u, 62u); tick(); br_engine_note_on(1u, 62u, 100u); tick(); }
            ticks(20);
            if (midi) br_midi(0x81u, 62u, 0u); else br_engine_note_off(1u, 62u);
            ticks(5);
            br_engine_note_off(1u, 50u);
            br_chord_voice_room = 7u; ticks(1500);
            for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) {
                br_chord_voice_t *c = &br_chord_voice[v];
                held += c->part == 1u && !c->pending && c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE;
            }
            if (held || br_live_count[1] || (br_env[1].stage != BR_ENV_OFF && br_env[1].stage != BR_ENV_RELEASE))
                fprintf(stderr, "%s, second strike %u blocks after the first: %u chord voices held, %u live notes, own voice stage %u\n",
                        midi ? "MIDI double strike" : "key up and down", gap, held, br_live_count[1], (unsigned)br_env[1].stage);
            assert(!held && br_live_count[1] == 0u);
            assert(br_env[1].stage == BR_ENV_OFF || br_env[1].stage == BR_ENV_RELEASE);
            tap(BTN_PLAY); assert(!br_playing); ticks(400);
        }
    printf("a note struck again while its first voice waits: nothing held after its key is up ok\n");
    printf("chord voices (%s): all passed\n", BR_FX_GLOBAL_DELAY ? "global delay" : "a delay per track");
    return 0;
}
