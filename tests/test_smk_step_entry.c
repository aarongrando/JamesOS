/* SMK-37 step entry with the keybed (Elektron-style): the keys held together are a chord group. A step pad
 * tapped or held while keys are down takes the group (notes, hardest velocity); a held pad follows the group;
 * with no pad held the group is what new steps get. Empty pads place on press and stay; a tap removes a step.
 * Recording: notes held together build one step's chord, stopped entry moves on once per chord.
 * Through the real functions (br_smk_kb_seq, br_step_press_*, br_record_note_*). Host only. */
#define DINGHY_HOST 1
#define DINGHY_SMK_PREVIEW 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t vel[37];
static uint32_t W[16];
static br_kb_mask_t held_keys;
static br_kb_mask_t K(uint32_t note) { return (br_kb_mask_t)1u << (note - 48u - 12u * (uint32_t)br_ui.octave); }
static void keys_down(br_kb_mask_t mask) { held_keys |= mask; br_smk_kb_seq(held_keys, mask, vel); }
static void keys_up(br_kb_mask_t mask) { held_keys &= ~mask; br_smk_kb_seq(held_keys, 0u, vel); }
static void pad_down(uint32_t i) { br_step_press_begin(W[i], 1, 0u); }
static void pad_up(void) { br_step_press_update(0u); }
static void tap(uint32_t i) { pad_down(i); pad_up(); }
static uint32_t st(uint32_t i) { return br_key_place(W[i]); }
static uint32_t on(uint32_t i) { return (br_part[0].step[st(i)] & BR_STEP_ON) != 0u; }
static uint32_t velo(uint32_t step) { return BR_STEP_VEL(br_part[0].step[step]); }
static int is(uint32_t step, const uint8_t *want, uint32_t wn)
{
    uint8_t n[BR_STEP_CHORD_NOTES];
    uint32_t c = br_step_chord_notes(0u, step, n);
    if (c != wn || memcmp(n, want, wn)) {
        printf("step %u has %u notes:", step, c);
        for (uint32_t i = 0; i < c; ++i) printf(" %u", n[i]);
        printf("\n");
        return 0;
    }
    return 1;
}
static void expect_msg(const char *want)
{
    if (strcmp(br_ui.message, want)) { printf("message \"%s\" want \"%s\"\n", br_ui.message, want); assert(0); }
}
static void record_at(uint32_t step, uint32_t eighths)
{
    uint32_t nominal = br_engine_step_duration(0, step), tick = nominal / 8u;
    br_record_position[0].revision = 0; br_record_position[0].step = (uint8_t)step;
    br_record_position[0].duration = nominal; br_record_position[0].elapsed = tick * eighths;
    br_record_position[0].unit = tick;
}

int main(void)
{
    static const uint8_t cmaj[3] = {60, 64, 67}, am[3] = {57, 60, 64}, g_b[2] = {55, 59}, d1[1] = {62};
    uint32_t k, n = 0u;
    br_app_init();
    br_ui.octave = 0; br_ui.part = 0u; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u; br_ui.step_bank = 0u;
    for (k = 0u; k < 27u && n < 16u; ++k) if (!br_black_key(k)) W[n++] = k;
    for (k = 0u; k < BR_STEPS; ++k) br_part[0].step[k] = 0u;
    br_part[0].length = 16u;
    memset(vel, 80, sizeof vel);
    assert(br_seq_grid_page());

    /* 1. Hold a chord, tap pads: each takes it at the hardest key's velocity, when the pad goes down. */
    vel[60 - 48] = 70; vel[64 - 48] = 110; vel[67 - 48] = 90;
    keys_down(K(60)); keys_down(K(64) | K(67));
    pad_down(2);
    assert(is(st(2), cmaj, 3) && velo(st(2)) == 110u);           /* on press, before the release */
    expect_msg("C4 E4 G4");
    pad_up();
    assert(is(st(2), cmaj, 3));
    tap(5); assert(is(st(5), cmaj, 3));
    tap(2); assert(is(st(2), cmaj, 3));                           /* a step already there: replaced, not removed */
    br_part[0].step[st(7)] = BR_NOTE_STEP(40, 50);
    tap(7); assert(is(st(7), cmaj, 3) && velo(st(7)) == 110u);
    keys_up(K(60) | K(64) | K(67));
    printf("chord held, pads tapped: each step takes the chord at velocity 110, on press, none removed ok\n");

    /* 2. Keys up: the last chord is what new steps get; a tap on a step removes it; one key makes a single. */
    tap(9); assert(is(st(9), cmaj, 3) && velo(st(9)) == 110u);
    tap(9); assert(!on(9));
    vel[62 - 48] = 64;
    keys_down(K(62)); keys_up(K(62));
    tap(10); assert(is(st(10), d1, 1) && velo(st(10)) == 64u && br_ui.seq_default[0][0].note == 62u);
    printf("last chord / note played is the default for new steps; a tap removes a step ok\n");

    /* 3. A held pad is live: an empty one is placed on press and kept; keys pressed together set it. */
    pad_down(11); assert(on(11) && is(st(11), d1, 1));
    pad_up(); assert(on(11));
    pad_down(11);
    keys_down(K(57)); keys_down(K(60)); keys_down(K(64));
    assert(is(st(11), am, 3) && br_ui.step_edit_active);
    keys_up(K(57) | K(60) | K(64));
    assert(is(st(11), am, 3));                                    /* letting go of keys keeps the notes */
    keys_down(K(55)); assert(st(11) < 16u && br_step_chord_notes(0u, st(11), (uint8_t[4]){0}) == 1u);   /* new group */
    keys_down(K(59)); assert(is(st(11), g_b, 2));
    keys_up(K(55) | K(59));
    pad_up();
    assert(is(st(11), g_b, 2) && br_ui.seq_default[0][0].note == 62u);   /* editing a step leaves the default */
    pad_down(12); keys_down(K(60)); keys_up(K(60)); pad_up();             /* an empty pad held, a key: kept */
    assert(on(12) && BR_STEP_NOTE(br_part[0].step[st(12)]) == 60u);
    printf("held pads: placed on press, follow the keys held together, kept on release ok\n");

    /* 4. Refusals: a fifth note, a chord wider than BR_STEP_CHORD_SPAN. */
    keys_down(K(53) | K(57) | K(60) | K(64)); keys_down(K(67));
    expect_msg("4 NOTES MAX");
    keys_up(K(53) | K(57) | K(60) | K(64) | K(67));
    tap(13); { static const uint8_t f4[4] = {53, 57, 60, 64}; assert(is(st(13), f4, 4)); }
    keys_down(K(53)); br_ui.octave = 1; br_smk_kb_seq(held_keys | (1u << 31), 1u << 31, vel);
    expect_msg("CHORD TOO WIDE");
    br_ui.octave = 0; held_keys = 0u; br_smk_kb_seq(0u, 0u, vel);
    printf("fifth note and too-wide chords refused ok\n");

    /* 5. Recording, stopped (step entry): a chord lands on one step, the cursor moves on once. */
    br_recording = 1u; br_playing = 0u; br_ui.cursor = 14u;
    assert(br_record_note_begin(0, 60, 100, 0, 0, 0));
    assert(br_record_note_begin(0, 64, 90, 0, 0, 0));
    assert(br_record_note_begin(0, 67, 120, 0, 0, 0));
    assert(br_ui.cursor == 15u && is(14u, cmaj, 3) && velo(14u) == 120u);
    br_record_note_finish(0, 60, 0); br_record_note_finish(0, 64, 0); br_record_note_finish(0, 67, 0);
    assert(br_record_note_begin(0, 62, 100, 0, 0, 0));
    assert(br_ui.cursor == 0u && is(15u, d1, 1) && is(14u, cmaj, 3));
    br_record_note_finish(0, 62, 0);
    printf("stopped recording: a held chord on one step, the cursor moves on once ok\n");

    /* 6. Recording, playing: notes held together on the same step build its chord; a later step stays apart. */
    br_part[0].division = 1u; br_playing = 1u; br_transport_prev = 1u;
    record_at(0u, 2u);
    assert(br_record_note_begin(0, 70, 90, 0, 0, 0));
    record_at(0u, 3u);
    assert(br_record_note_begin(0, 74, 100, 0, 0, 0));
    { static const uint8_t two[2] = {70, 74}; assert(is(0u, two, 2) && velo(0u) == 100u); }
    record_at(4u, 0u);
    br_seq_clock[0] += 4u * br_engine_step_duration(0, 0);   /* four steps on: far outside the 80 ms chord window */
    assert(br_record_note_begin(0, 77, 80, 0, 0, 0));
    { static const uint8_t one[1] = {77}, two[2] = {70, 74}; assert(is(4u, one, 1) && is(0u, two, 2)); }
    br_recording = 0u; br_playing = 0u; br_record_note_cancel_all();
    printf("playing recording: same-step notes make a chord, other steps stay single ok\n");

    printf("smk step entry: all passed\n");
    return 0;
}
