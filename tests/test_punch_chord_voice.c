/* Punch and the chord voices (owner, 8 Dec 2026): a punch effect stops no voice unless it needs a voice's
 * memory, and then it takes it through the voice load balancer, not by a rule of its own. Only ECHO needs
 * memory, one delay line (instrument_audio.c br_engine_punch_echo_line, br_chord_echo_give).
 * Through the real app: PLAY, the sequencer, the audio callback, the output stage. Built twice by
 * run_punch_chord_voice.py: with the global delay (both products) and with a delay per track.
 * Host only; never touches hardware. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>
#if !BR_CHORD_VOICE
#error "requires chord voices"
#endif

/* The lines ECHO may use: with the global delay every line but the shared delay's; with a delay per track the
 * line of the last track with no delay send (here the drums': every send is 0). */
#if BR_FX_GLOBAL_DELAY
#define ECHO_LINES 0xeu
#define ECHO_COUNT 3u
#else
#define ECHO_LINES 0x8u
#define ECHO_COUNT 1u
#endif

static int32_t blk[2u * HALF_FRAMES];
static void tick(void)
{
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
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
static uint32_t voices(void)
{
    uint32_t n = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) n += br_chord_voice[v].part != 255u;
    return n;
}
static uint32_t fading(void)
{
    uint32_t n = 0;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) n += br_chord_voice[v].shed != 0u;
    return n;
}
/* The echo's lines that chord voices hold; how many of those voices sound, and how many wait for their start. */
static uint32_t echo_lines_lent(uint32_t *sounding, uint32_t *waiting)
{
    uint32_t lines = 0u;
    *sounding = *waiting = 0u;
    for (uint32_t v = BR_CHORD_DELAY_VOICE; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->lend_delay == 255u || !(ECHO_LINES & (1u << c->lend_delay))) continue;
        lines |= 1u << c->lend_delay;
        if (c->part != 255u && c->pending) ++*waiting;
        else if (c->part != 255u && c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE) ++*sounding;
    }
    return lines;
}
/* Seven extra notes at step 1: the three memory voices and all four delay lines. */
static void seven_voices(void)
{
    clear();
    step(0, 0, 60, 4, 7, 11); step(1, 0, 48, 3, 7, 10); step(2, 0, 55, 4, 0, 0);
}
static void start(void) { br_chord_voice_room = 7u; tap(BTN_PLAY); assert(br_playing); }
static void stop(void) { br_punch_effect = 0u; tap(BTN_PLAY); assert(!br_playing); ticks(400); }
/* PLAY, then on to the block in which every line the echo may use has a sounding voice. */
static void start_full(void)
{
    uint32_t t, snd, wait;
    start();
    for (t = 0; t < 60u && !(echo_lines_lent(&snd, &wait) == ECHO_LINES && snd == ECHO_COUNT); ++t) tick();
    assert(echo_lines_lent(&snd, &wait) == ECHO_LINES && snd == ECHO_COUNT && voices() == 7u);
}
static int line_is_zero(uint32_t q)
{
    for (uint32_t i = 0; i < BR_FX_DELAY_SAMPLES; ++i) if (br_delay_line[q][i]) return 0;
    return 1;
}

int main(void)
{
    uint32_t kills, steals, refusals, snd, wait, t, held;
    br_app_init();
    ticks(50);
    sound(0, 8); sound(1, 13); sound(2, 0);            /* DUAL WAVE, WAVETABLE, ANALOG VCF: all three lend */
    ticks(20);

    /* LOOP, FILTER and TREM need no memory: with a sounding voice on every delay line, nothing changes. */
    seven_voices(); start_full();
    kills = br_chord_kills; steals = br_chord_steals; refusals = br_chord_refusals;
    for (uint32_t effect = 4u; effect; effect = effect == 4u ? 3u : effect == 3u ? 1u : 0u) {
        br_punch_effect = effect; ticks(3);
        assert(br_fx_delay_lent == 0xfu && !br_fx_delay_echo && !br_chord_echo_want && !fading());
        assert(br_chord_kills == kills);
    }
    br_punch_effect = 0u; ticks(2);
    printf("punch TREM, FILTER, LOOP with seven voices: no voice stopped, no line taken ok\n");
    stop();

    /* ECHO with its line free: it takes it (the highest it may use), and no voice is touched. */
    clear(); step(0, 0, 60, 4, 7, 11);
    start(); ticks(12);
    assert(voices() == 3u && !(br_fx_delay_lent & ECHO_LINES));
    kills = br_chord_kills; steals = br_chord_steals; refusals = br_chord_refusals;
    br_punch_effect = 2u; ticks(2);
    assert(br_fx_delay_echo == 8u && br_punch_dsp.line == br_delay_line[3] && !br_chord_echo_want);
    assert(voices() == 3u && !fading() && br_chord_kills == kills && br_chord_steals == steals && br_chord_refusals == refusals);
    ticks(6);                                          /* the echo runs: it writes its line */
    assert(!line_is_zero(3u));
    br_punch_effect = 0u; ticks(2);
    assert(!br_fx_delay_echo && !br_punch_dsp.line && line_is_zero(3u));
    printf("punch ECHO with a free line: taken, voices untouched; zeroed and free when it ends ok\n");
    stop();

    /* ECHO with a sounding voice on every line it may use: one voice goes, the one the balancer gives up
     * first (the lowest priority), faded over a block, and only its line; every other voice plays on. The
     * line is the echo's while it is held: the next chord's notes go elsewhere. */
    seven_voices(); step(0, 6, 62, 3, 7, 10); start_full();
    kills = br_chord_kills; steals = br_chord_steals; refusals = br_chord_refusals;
    {
        br_chord_voice_t *low = 0;
        uint32_t line, others = 0u;
        for (uint32_t v = BR_CHORD_DELAY_VOICE; v < BR_CHORD_VOICES; ++v) {
            br_chord_voice_t *c = &br_chord_voice[v];
            if (c->lend_delay != 255u && (ECHO_LINES & (1u << c->lend_delay)) && (!low || c->rank > low->rank)) low = c;
        }
        line = low->lend_delay;
        br_punch_effect = 2u;
        for (t = 0; t < 6u && !br_fx_delay_echo; ++t) { tick(); assert(fading() <= 1u); }
        assert(t >= 2u && t <= 3u);                    /* asked, faded, given: not at once, not late */
        assert(br_fx_delay_echo == 1u << line && br_punch_dsp.line == br_delay_line[line] && !br_chord_echo_want);
        assert(low->part == 255u && low->lend_delay == 255u && !(br_fx_delay_lent & (1u << line)));
        assert(br_fx_delay_lent == (0xfu & ~(1u << line)));
        assert(br_chord_steals == steals + 1u && br_chord_kills == kills && br_chord_refusals == refusals);
        for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) others += br_chord_voice[v].part != 255u;
        assert(others == 6u && !fading());
        held = 1u << line;
    }
    for (t = 0; t < 400u && br_step_pos[0] < 8u; ++t) {   /* through the second chord with the echo held */
        tick();
        assert(br_fx_delay_echo == held && !(br_fx_delay_lent & held) && br_chord_kills == kills);
    }
    assert(t < 400u);
    br_punch_effect = 0u; ticks(2);
    assert(!br_fx_delay_echo && !br_punch_dsp.line && line_is_zero(held == 8u ? 3u : held == 4u ? 2u : 1u));
    printf("punch ECHO with a voice on every line: one voice faded for it, the rest play on ok\n");

    /* ECHO with only idle voices on its lines (kept between chords while the sequencer runs): it takes one,
     * and nothing is stopped. */
    for (t = 0; t < 4000u && !(echo_lines_lent(&snd, &wait) == ECHO_LINES && !snd && !wait && !voices()); ++t) tick();
    assert(echo_lines_lent(&snd, &wait) == ECHO_LINES && !voices() && br_playing);
    kills = br_chord_kills; steals = br_chord_steals; refusals = br_chord_refusals;
    br_punch_effect = 2u; ticks(3);
    assert(br_fx_delay_echo == 8u && br_punch_dsp.line == br_delay_line[3] && !(br_fx_delay_lent & 8u));
    assert((br_fx_delay_lent & ECHO_LINES) == (ECHO_LINES & ~8u));
    assert(br_chord_kills == kills && br_chord_steals == steals && br_chord_refusals == refusals);
    br_punch_effect = 0u; ticks(2);
    assert(!br_fx_delay_echo);
    printf("punch ECHO with idle voices on its lines: an idle line taken, nothing stopped ok\n");
    stop();
    assert(!br_fx_delay_lent && !br_fx_delay_echo);

    /* ECHO pressed while a voice still waits for its start on the last line: that waiting note is given up
     * and its line goes at once; no sounding voice is touched. */
    seven_voices(); start();
    for (t = 0; t < 60u && echo_lines_lent(&snd, &wait) != ECHO_LINES; ++t) tick();
    assert(echo_lines_lent(&snd, &wait) == ECHO_LINES && wait);
    kills = br_chord_kills; steals = br_chord_steals; refusals = br_chord_refusals;
    br_punch_effect = 2u; ticks(2);
    assert(br_fx_delay_echo && br_punch_dsp.line && !fading());
    assert(br_chord_refusals == refusals + 1u && br_chord_steals == steals + 1u && br_chord_kills == kills);
    br_punch_effect = 0u; ticks(40); stop();
    assert(!br_fx_delay_echo && !br_fx_delay_lent);
    printf("punch ECHO while a voice waits on the last line: the waiting note given up, none sounding ok\n");

    /* The same, but the waiting note is a played one whose key is already up (late_off), and its pitch was
     * struck again on a voice of its own: ECHO gives the waiting note up and hands nothing to the track's own
     * voice. Before the fix (v1.0.x fab5b48, here in br_chord_voice_refuse) the give-up found the second
     * strike's note by pitch and moved it to the track's voice: its note-off then reached only that voice,
     * and the second strike's chord voice sounded on with no key down. The played state is set by hand on
     * the waiting voice; the give-up is the real one, through ECHO and the balancer. */
    seven_voices(); start();
    for (t = 0; t < 60u && echo_lines_lent(&snd, &wait) != ECHO_LINES; ++t) tick();
    assert(echo_lines_lent(&snd, &wait) == ECHO_LINES && wait);
    {
        br_chord_voice_t *w = 0;
        uint32_t part, note, own_note, n;
        for (uint32_t v = BR_CHORD_DELAY_VOICE; v < BR_CHORD_VOICES; ++v) {
            br_chord_voice_t *c = &br_chord_voice[v];
            if (c->part != 255u && c->pending && c->lend_delay != 255u && (ECHO_LINES & (1u << c->lend_delay))) w = c;
        }
        assert(w && w->tail_part == 255u);
        part = w->part; note = w->note; own_note = br_env[part].note;
        w->root = (uint8_t)(0x80u | note); w->late_off = 1u;      /* a played note, its key let go */
        n = br_live_count[part];                                   /* the second strike, on a voice of its own */
        br_live_notes[part][n].note = (uint8_t)note; br_live_notes[part][n].velocity = (uint8_t)(0x80u | 100u);
        br_live_notes[part][n].count = 1u; br_live_count[part] = n + 1u;
        refusals = br_chord_refusals;
        br_punch_effect = 2u; ticks(2);
        assert(br_fx_delay_echo && br_chord_refusals == refusals + 1u && w->part == 255u);
        assert(br_live_count[part] == n + 1u && br_live_notes[part][n].note == note);
        assert(br_live_notes[part][n].velocity & 0x80u);           /* still the second strike's chord voice's */
        assert(br_env[part].note == own_note);                     /* the track's voice did not take it */
        br_live_count[part] = n;
        br_punch_effect = 0u; ticks(40); stop();
        assert(!br_fx_delay_echo && !br_fx_delay_lent);
    }
    printf("punch ECHO gives up a played note whose key is up: nothing handed to the track's voice ok\n");
    printf("punch and chord voices (%s) passed\n", BR_FX_GLOBAL_DELAY ? "global delay" : "a delay per track");
    return 0;
}
