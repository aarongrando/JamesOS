/* SPDX-License-Identifier: GPL-3.0-only */
/* JCP, steps of a pattern that is not the playing one (capability 0x1000000), through the real app loop, pattern
 * owner, hand-over mailbox and audio render: read and write of a stored pattern while another plays, the playing
 * pattern untouched, the same result as selecting the pattern and doing it there, refusals, a pattern made by a
 * write, a full store, PATTERN_INFO with a pattern. Host only; never accesses hardware. */
#define DINGHY_HOST 1
#define BR_PATTERN_TRANSITION_TEST 1
#define BR_PATTERN_TEST_IRQ_TRACK 1
#define DINGHY_DEVICE_SAVE_TEST 1
#define BR_PATTERN_SONG 1
#define BR_PATTERN_OWNER_HOST 1
#define BR_PATTERN_BANK 1
#define BR_PATTERN_SNAPSHOT_MONOLITHIC_TEST 1
#define FM1_PATTERN_TICK_CLAIM 1
#define BR_MIDI_CLOCK 1
#define FM1_PATTERN_AUDIO_IRQ 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

#undef br_ps_select
#undef br_ps_copy_pattern
#undef br_ps_paste_pattern
#define BR_SPLIT_AUDIO 1
#include "../firmware/src/pattern_snapshot.c"
#include "../firmware/src/pattern_storage_codec.c"
#include "../firmware/src/pattern_bank.c"
#include "../firmware/src/pattern_owner.c"
#include "../firmware/src/pattern_song.c"
#define put32 project_put32
#define get32 project_get32
#include "../firmware/src/pattern_project.c"
#undef put32
#undef get32

/* The instrument's sizes (dinghy.c): arena 8432, encode scratch 4335, one hand-over slot that is the staging snapshot. */
static br_pattern_irq_publication pub;
static uint8_t owner_arena[8432], owner_codec[4335];
static br_pattern_snapshot owner_live, owner_work;
static int owner_quiet(void *ctx) { (void)ctx; return !br_playing && br_diagnostic_restore_in_progress; }

static int failures, checks;
#define CHECK(c) do { ++checks; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static void ui_tick(void) { ++fm1_ms; br_app_tick(); br_jcp_watch(); }
static void button(unsigned b)
{
    fm1_in.buttons |= 1u << b; host_pressed |= 1u << b; ui_tick();
    fm1_in.buttons &= ~(1u << b); host_released |= 1u << b; ui_tick();
}
/* One audio block, then one pass of the app loop (as the instrument interleaves them). */
static void step(void)
{
    int32_t out[BR_BLOCK * 2u] = {0};
    assert(app_audio(out, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
    assert(!br_pattern_host_error);
    ui_tick();
}
static void steps(unsigned n) { while (n--) step(); }
static void select_stopped(unsigned k)
{
    assert(!br_playing && br_quiescent_transaction_begin());
    assert(br_ps_select(k));
    br_quiescent_transaction_end();
}

/* ---- a client written from the protocol description ---- */
static uint8_t reply[160]; static uint32_t reply_n, seq;
static uint32_t request(uint32_t cmd, const uint8_t *body, uint32_t n)
{
    static uint8_t msg[600], wire[700]; uint32_t i, sum = 0u, w, length;
    msg[0] = 1u; msg[1] = 0u; msg[2] = (uint8_t)++seq; msg[3] = (uint8_t)cmd; msg[4] = (uint8_t)n; msg[5] = (uint8_t)(n >> 8);
    if (n) memcpy(msg + 6, body, n);
    for (i = 0; i < 6u + n; ++i) sum += msg[i];
    msg[6u + n] = (uint8_t)~sum;
    wire[0] = 0x7D; wire[1] = 0x4A; wire[2] = 0x43;
    w = 3u + jcp_pack7(msg, 7u + n, wire + 3);
    jcp_host_len = 0u;
    CHECK(br_jcp_frame(wire, w) == 1);
    if (!jcp_host_len) { reply_n = 0u; return 0xFFu; }
    (void)jcp_unpack7(jcp_host_out + 4, jcp_host_len - 5u, msg, sizeof msg);
    length = (uint32_t)msg[4] | (uint32_t)msg[5] << 8;
    CHECK(msg[2] == (uint8_t)seq && msg[3] == cmd && length <= 120u);
    memcpy(reply, msg + 6, length); reply_n = length;
    return reply[0];
}
#define PLAYING 255u
#define LIVE 256u                               /* no pattern byte at all: the request of older clients */
typedef uint8_t record[JCP_STEP_BYTES];
static void lane_place(unsigned k, uint8_t *track, uint8_t *lane)
{ *track = (uint8_t)(k < BR_SYNTH_PARTS ? k : BR_DRUM_PART); *lane = (uint8_t)(k < BR_SYNTH_PARTS ? 0u : k - BR_SYNTH_PARTS); }
/* All 64 steps of one lane (0..6) with STEPS_READ. Returns the result of the first request that is not OK. */
static uint32_t read_lane(unsigned pattern, unsigned k, record out[BR_STEPS])
{
    uint8_t q[5]; uint32_t s, r;
    lane_place(k, &q[0], &q[1]);
    for (s = 0u; s < BR_STEPS; s += 11u) {
        q[2] = (uint8_t)s; q[3] = (uint8_t)(BR_STEPS - s < 11u ? BR_STEPS - s : 11u); q[4] = (uint8_t)pattern;
        r = request(0x30, q, pattern == LIVE ? 4u : 5u);
        if (r != JCP_OK) return r;
        CHECK(reply_n == 2u + q[3] * JCP_STEP_BYTES && reply[1] == q[3]);
        memcpy(out[s], reply + 2, q[3] * JCP_STEP_BYTES);
    }
    return JCP_OK;
}
static uint32_t read_pattern(unsigned pattern, record out[7][BR_STEPS])
{
    uint32_t k, r;
    for (k = 0u; k < 7u; ++k) if ((r = read_lane(pattern, k, out[k])) != JCP_OK) return r;
    return JCP_OK;
}
/* count steps from first with STEPS_WRITE; the per-step results are left in reply + 2. */
static uint32_t write_steps(unsigned pattern, unsigned k, unsigned first, unsigned count, const uint8_t *records)
{
    static uint8_t q[5 + 50 * JCP_STEP_BYTES]; uint32_t n = 4u + count * JCP_STEP_BYTES;
    lane_place(k, &q[0], &q[1]); q[2] = (uint8_t)first; q[3] = (uint8_t)count;
    memcpy(q + 4, records, count * JCP_STEP_BYTES);
    if (pattern != LIVE) q[n++] = (uint8_t)pattern;
    return request(0x31, q, n);
}
/* STEPS_SPARSE of every lane: the steps that are on, into out (others left zero). Returns the result of the first part
 * that is not OK; *parts counts the parts. */
static uint32_t sparse(unsigned pattern, record out[7][BR_STEPS], unsigned *parts)
{
    uint8_t q[4] = {(uint8_t)pattern, 0x7F, 0, 0}, m[160]; const uint8_t *w; uint32_t n, k, r;
    memset(out, 0, 7u * BR_STEPS * JCP_STEP_BYTES); *parts = 0u;
    while (jcp_host_notice_take(&w)) { }
    r = request(0x36, q, 4);
    if (r != JCP_OK) return r;
    memcpy(m + 6, reply, reply_n); n = reply_n;
    for (;;) {
        CHECK(m[8] == (uint8_t)*parts);
        for (k = 9u; k + 12u <= 6u + n; k += 12u) { CHECK(m[k] < 7u && m[k + 1] < BR_STEPS && (m[k + 2] & 1u)); memcpy(out[m[k]][m[k + 1]], m + k + 2u, JCP_STEP_BYTES); }
        ++*parts;
        if (!(m[7] & 1u)) return JCP_OK;
        { uint32_t tries = 0u; while (!(n = jcp_host_notice_take(&w)) && tries++ < 50u) ui_tick(); }
        if (!n) { CHECK(!"a stream part did not arrive"); return 0xFEu; }
        (void)jcp_unpack7(w + 4, n - 5u, m, sizeof m);
        CHECK(m[3] == 0x36u && m[2] == (uint8_t)seq);
        n = (uint32_t)m[4] | (uint32_t)m[5] << 8;
        if (m[6] != JCP_OK) return m[6];
    }
}
static uint32_t pattern_info(int pattern)
{ uint8_t b = (uint8_t)pattern; return request(0x34, &b, pattern < 0 ? 0u : 1u); }
static uint32_t used_mask(void) { CHECK(pattern_info(-1) == JCP_OK); return (uint32_t)reply[3] | (uint32_t)reply[4] << 8; }
static uint32_t pattern_select(unsigned k) { uint8_t b = (uint8_t)k; return request(0x33, &b, 1); }

static uint32_t rng = 0x1234567u;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
/* A drum hit whose byte 7 holds a sound of its own (bits 6-7), a retrigger spacing (3-5) and 1..7 extra hits (0-2).
 * Over 16 steps a lane has every sound four times; two patterns with adjacent numbers differ in sound at every step. */
static void sound_record(unsigned pattern, unsigned lane, unsigned at, uint8_t *r)
{
    memset(r, 0, JCP_STEP_BYTES);
    r[0] = (uint8_t)(1u | (at & 1u) << 2); r[1] = (uint8_t)(48u + lane); r[2] = (uint8_t)(90u + at); r[3] = 16u;
    r[7] = (uint8_t)(((at + lane + pattern) & 3u) << 6 | ((at + 3u * pattern) & 7u) << 3 | (1u + (at + lane) % 7u));
}
/* The pattern's four drum lanes, read by STEPS_READ and (by number or PLAYING) STEPS_SPARSE, are exactly `want`. */
static void check_drums(unsigned pattern, record want[BR_DRUM_LANES][BR_STEPS])
{
    static record got[BR_STEPS], some[7][BR_STEPS]; unsigned parts;
    if (pattern != LIVE) CHECK(sparse(pattern, some, &parts) == JCP_OK);
    for (unsigned l = 0u; l < BR_DRUM_LANES; ++l) {
        CHECK(read_lane(pattern, BR_SYNTH_PARTS + l, got) == JCP_OK);
        for (unsigned s = 0u; s < BR_STEPS; ++s) {
            CHECK(got[s][0] == want[l][s][0] && got[s][7] == want[l][s][7]);
            if (!(want[l][s][0] & 1u)) continue;                /* an empty step: only that it is empty, byte 7 too */
            CHECK(!memcmp(got[s], want[l][s], JCP_STEP_BYTES));
            if (pattern != LIVE) CHECK(!memcmp(some[BR_SYNTH_PARTS + l][s], want[l][s], JCP_STEP_BYTES));
        }
    }
}
/* A step record as a client might send it: mostly valid, some off, some that must be refused. */
static void random_record(unsigned k, uint8_t *r)
{
    uint32_t kind = rnd() % 16u;
    memset(r, 0, JCP_STEP_BYTES);
    if (kind == 0u) return;                                     /* off */
    r[0] = 1u; r[1] = (uint8_t)(rnd() % 128u); r[2] = (uint8_t)(rnd() % 128u);
    { uint32_t length = rnd() % 5u ? rnd() % 65u : rnd() % (BR_STEP_LENGTH_MAX + 1u); r[3] = (uint8_t)length; r[4] = (uint8_t)(length >> 8); }
    r[5] = (uint8_t)(rnd() % BR_STEP_COND_COUNT); r[6] = (uint8_t)(int8_t)((int32_t)(rnd() % 41u) - 20);
    if (k < BR_SYNTH_PARTS) {
        if (rnd() & 1u) r[0] |= 2u;
        if (rnd() % 3u == 0u) { r[7] = (uint8_t)(rnd() % 13u); r[8] = (uint8_t)(rnd() % 20u); r[9] = (uint8_t)(rnd() % 32u); }
    } else {
        if (rnd() & 1u) r[0] |= 4u;
        r[7] = (uint8_t)(rnd() % 64u);
    }
    if (kind == 1u) r[1] = 200u;                                /* refused: note */
    if (kind == 2u) r[5] = BR_STEP_COND_COUNT;                  /* refused: condition */
    if (kind == 3u && k < BR_SYNTH_PARTS) r[9] = 40u;           /* refused: chord offset */
}
static void mark_pattern(unsigned k)             /* pattern k: note 50 + k on track 1 step 1, a kick on every beat */
{
    select_stopped(k);
    for (unsigned p = 0; p < BR_PARTS; ++p) for (unsigned i = 0; i < BR_STEPS; ++i) for (unsigned l = 0; l < (p == BR_DRUM_PART ? BR_DRUM_LANES : 1u); ++l) br_step_trigger_clear(p, i, l);
    for (unsigned p = 0; p < BR_PARTS; ++p) { br_part[p].length = 16u; br_part[p].division = 1u; }
    { record r = {1, (uint8_t)(50u + k), 100, 16, 0, 0, 0, 0, 0, 0}, d = {1, 60, 100, 0, 0, 0, 0, 0, 0, 0};
      CHECK(write_steps(LIVE, 0, 0, 1, r) == JCP_OK);
      for (unsigned i = 0; i < 16u; i += 4u) CHECK(write_steps(LIVE, 3, i, 1, d) == JCP_OK); }
}
static unsigned heard(void) { return br_seq_note[0]; }
static unsigned bar_note;                        /* track 1's note in the block that crossed the bar line: the new bar's first step */
static void wait_bar(void)                       /* until the next bar line has passed and a switch on it has finished */
{
    unsigned bars = br_pattern_irq_bar_count(), guard = 0;
    while (br_pattern_irq_bar_count() == bars) { step(); assert(++guard < 200000u); }
    bar_note = heard();
    steps(12);
}

/* Exercise the notice clock independently of the audio block size. */
static void notice_run(uint32_t ms) { while (ms--) ui_tick(); }

static uint16_t playing_ping(void)
{
    uint32_t p, sum = br_master.revision + br_bpm + br_swing + br_playing * 7u;
    sum += br_ps_state.changes + br_ps_state.active * 11u + br_ps_state.used;
    for (p = 0u; p < BR_PARTS; ++p) sum += br_part[p].revision * (p + 3u);
    CHECK(request(0x03u, 0, 0) == JCP_OK && reply_n == 9u && reply[1] == 1u);
    CHECK((reply[2] | (uint16_t)reply[3] << 8) == (uint16_t)(sum ^ sum >> 16));
    return (uint16_t)(reply[2] | (uint16_t)reply[3] << 8);
}

/* Check the wire, including the PING value a listener can compare to a cached snapshot. */
static void expect_playing_notices(uint32_t states, uint32_t songs, uint32_t other)
{
    const uint8_t *wire;
    uint8_t m[160];
    uint16_t counter = playing_ping();
    uint32_t n, state_count = 0u, song_count = 0u, other_count = 0u;
    while ((n = jcp_host_notice_take(&wire))) {
        uint32_t d = jcp_unpack7(wire + 4u, n - 5u, m, sizeof m);
        CHECK(d >= 8u && m[1] == 2u && m[6] == JCP_OK);
        if (m[3] == 0x41u) { ++state_count; CHECK(m[4] == 20u && m[7] == 1u); }
        else if (m[3] == 0x39u) { ++song_count; CHECK(m[4] == 1u); }
        else { ++other_count; CHECK(m[3] == 0x03u && m[4] == 3u && (m[7] | (uint16_t)m[8] << 8) == counter); }
    }
    if (state_count != states || song_count != songs || other_count != other)
        printf("notices at %u ms: %u STATE, %u SONG, %u OTHER, expected %u, %u and %u\n",
               (unsigned)fm1_ms, state_count, song_count, other_count, states, songs, other);
    CHECK(state_count == states && song_count == songs && other_count == other);
}

static void advance_steps(uint32_t count)
{
    while (count--) { br_step_pos[0] = (br_step_pos[0] + 1u) % 16u; notice_run(125); }
}

static void test_playing_notices(void)
{
    const uint8_t hello[] = {0x34, 0x12, 1, 1, 3, 't', 0}, *wire;
    uint32_t i, original = br_part[0].sound.plaits_harmonics;
    uint16_t before;
    br_saved_sound_take();
    br_playing = 1u; br_mpe_part = 0u; br_midi_channels[0] = 1u;
    while (jcp_host_notice_take(&wire)) { }
    CHECK(request(0x01, hello, sizeof hello) == JCP_OK);
    notice_run(50);
    before = playing_ping();
    for (i = 0u; i < 5u; ++i) {
        advance_steps(8); expect_playing_notices(4u, 0u, 0u);
        CHECK(playing_ping() == before);                /* no change from five seconds of playback */
    }
    /* CC and OCT- + SAVE both change a sound. A playhead STATE falls inside each watch window. */
    advance_steps(1);
    br_midi(0xB0u, 75u, (uint8_t)(original ^ 1u));
    CHECK(br_part[0].sound.plaits_harmonics == (original ^ 1u) && playing_ping() != before);
    advance_steps(3); expect_playing_notices(2u, 0u, 1u);
    before = playing_ping();
    advance_steps(1); br_sounds_reload();
    CHECK(br_part[0].sound.plaits_harmonics == original && playing_ping() != before);
    advance_steps(3); expect_playing_notices(2u, 0u, 1u);
    /* A CC sweep needs one refresh after the final value, not one per event. */
    for (i = 0u; i < 25u; ++i) { br_midi(0xB0u, 71u, (uint8_t)i); notice_run(10); }
    expect_playing_notices(0u, 0u, 0u);
    advance_steps(4); expect_playing_notices(2u, 0u, 1u);
    /* Leave eight STATE messages waiting. A failed OTHER must be retried once room returns. */
    for (i = 0u; i < 8u; ++i) { advance_steps(1); notice_run(125); }
    before = playing_ping();
    br_midi(0xB0u, 75u, (uint8_t)(original ^ 2u)); notice_run(300);
    CHECK(playing_ping() != before);
    expect_playing_notices(8u, 0u, 0u);
    notice_run(500); expect_playing_notices(0u, 0u, 1u);
    notice_run(500); expect_playing_notices(0u, 0u, 0u);
    /* Bar crossings change the PING counter and send SONG, even within one block.
     * Only a simultaneous sound edit should add OTHER. */
    br_playing = 0u; notice_run(50);
    br_ps_state.song_length = 2u;
    br_ps_state.entry[0].pattern = br_ps_state.entry[1].pattern = br_ps_state.active;
    br_ps_state.entry[0].bars = br_ps_state.entry[1].bars = 2u;
    CHECK(fm1_arr_set_mode(&br_ps_state, FM1_SONG_MODE_SONG) == FM1_ARR_OK);
    br_playing = 1u; notice_run(100);
    CHECK(br_ps_state.song_enabled && br_ps_state.song_position == 0u);
    while (jcp_host_notice_take(&wire)) { }
    before = playing_ping();
    br_midi(0xB0u, 75u, (uint8_t)(original ^ 3u)); notice_run(75);
    CHECK(fm1_arr_bar(&br_ps_state) && !br_ps_state.song_position && playing_ping() != before);
    notice_run(400); expect_playing_notices(0u, 1u, 1u);
    br_sounds_reload(); notice_run(75);
    CHECK(fm1_arr_bar(&br_ps_state) && br_ps_state.song_position == 1u);
    notice_run(400); expect_playing_notices(1u, 1u, 1u);
    before = playing_ping();
    CHECK(fm1_arr_bar(&br_ps_state) && playing_ping() != before);
    notice_run(400); expect_playing_notices(0u, 1u, 0u);
    br_playing = 0u;
}

int main(void)
{
    static record a[7][BR_STEPS], b[7][BR_STEPS], c[7][BR_STEPS];
    static br_pattern_snapshot before, after, twin;
    unsigned parts, k, s;

    br_app_init(); fm1_ms = 2000; br_bpm = 240;
    for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) br_load_preset(p, BR_FIRST_PLAITS);
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    assert(br_quiescent_transaction_begin());
    assert(br_ps_host_init(owner_arena, sizeof owner_arena, &owner_live, &owner_work, 0, owner_codec, sizeof owner_codec, owner_quiet, 0));
    assert(br_ps_runtime_bind(&pub, &owner_work, 0, 0));
    br_quiescent_transaction_end();
    assert(fm1_arr_set_mode(&br_ps_state, FM1_SONG_MODE_PATTERN) == FM1_ARR_OK);
    mark_pattern(0); mark_pattern(1); mark_pattern(2); select_stopped(0);

    /* 1. HELLO names the capability; patterns 0..2 are used. */
    { uint8_t h[8] = {1, 2, 1, 1, 0, 't', 0};
      CHECK(request(0x01, h, 7) == JCP_OK && ((uint32_t)reply[11] & 1u));
      CHECK(used_mask() == 7u); }

    /* 2. A stored pattern reads as it does when it is selected: STEPS_READ and STEPS_SPARSE of pattern 1 while
     *    pattern 0 is the active one, then the same after selecting it. Naming the active pattern reads the live one. */
    CHECK(read_pattern(1, a) == JCP_OK);
    CHECK(sparse(1, b, &parts) == JCP_OK && parts == 1u);
    CHECK(a[0][0][0] == 1u && a[0][0][1] == 51u && a[3][4][0] == 1u && a[3][5][0] == 0u);
    for (k = 0u; k < 7u; ++k) for (s = 0u; s < BR_STEPS; ++s) if (a[k][s][0] & 1u) CHECK(!memcmp(a[k][s], b[k][s], JCP_STEP_BYTES)); else CHECK(!b[k][s][0]);
    CHECK(read_pattern(0, b) == JCP_OK && read_pattern(PLAYING, c) == JCP_OK && !memcmp(b, c, sizeof b) && b[0][0][1] == 50u);
    select_stopped(1);
    CHECK(read_pattern(LIVE, b) == JCP_OK && !memcmp(a, b, sizeof a));
    select_stopped(0);
    puts("read: a stored pattern reads as it does selected");

    /* 3. While pattern 0 plays, pattern 2 is written lane by lane. Pattern 0's fields do not change, the transport
     *    runs on and bar lines keep coming. */
    button(BTN_PLAY); steps(8);
    CHECK(br_playing && br_ps_state.active == 0u && heard() == 50u);
    assert(!br_pattern_snapshot_capture(&before));
    { unsigned bars = br_pattern_irq_bar_count(); static uint8_t recs[50 * JCP_STEP_BYTES]; uint32_t ok = 0u, bad = 0u;
      for (k = 0u; k < 7u; ++k) for (s = 0u; s < BR_STEPS; s += 16u) {
          for (unsigned i = 0; i < 16u; ++i) random_record(k, recs + i * JCP_STEP_BYTES);
          CHECK(write_steps(2, k, s, 16, recs) == JCP_OK && reply_n == 18u && reply[1] == 16u);
          for (unsigned i = 0; i < 16u; ++i) { if (reply[2 + i] == JCP_OK) ++ok; else { ++bad; CHECK(reply[2 + i] == JCP_BAD_ARGUMENT); } }
          steps(3);
      }
      CHECK(ok > 300u && bad > 20u);
      assert(!br_pattern_snapshot_capture(&after));
      CHECK(!memcmp(&before, &after, sizeof before));
      wait_bar();
      CHECK(br_playing && br_ps_state.active == 0u && bar_note == 50u && br_pattern_irq_bar_count() > bars);
      printf("write while playing: %u steps taken, %u refused, the playing pattern unchanged\n", ok, bad); }
    CHECK(read_pattern(2, a) == JCP_OK);
    CHECK(sparse(2, b, &parts) == JCP_OK && parts >= 8u);
    for (k = 0u; k < 7u; ++k) for (s = 0u; s < BR_STEPS; ++s) if (a[k][s][0] & 1u) CHECK(!memcmp(a[k][s], b[k][s], JCP_STEP_BYTES)); else CHECK(!b[k][s][0]);
    printf("sparse: a stored pattern in %u parts\n", parts);

    /* 4. A queued switch: stored patterns answer BUSY until it has happened; then pattern 0 is the stored one, with
     *    what it had, and the pattern written in 3 plays as written. */
    { record one = {1, 77, 100, 16, 0, 0, 0, 0, 0, 0};
      CHECK(write_steps(2, 0, 0, 1, one) == JCP_OK);
      CHECK(pattern_select(2) == JCP_OK); ui_tick();
      CHECK(br_ps_state.queued == 2u);
      CHECK(read_lane(1, 0, a[0]) == JCP_BUSY && read_lane(2, 0, a[0]) == JCP_BUSY && read_lane(0, 0, a[0]) == JCP_BUSY);
      CHECK(write_steps(1, 0, 0, 1, one) == JCP_BUSY && sparse(1, b, &parts) == JCP_BUSY && pattern_info(1) == JCP_BUSY);
      CHECK(read_lane(PLAYING, 0, a[0]) == JCP_OK && a[0][0][1] == 50u);
      wait_bar();
      CHECK(br_playing && br_ps_state.active == 2u && br_ps_state.queued == FM1_PATTERN_NONE && bar_note == 77u);
      CHECK(read_lane(0, 0, a[0]) == JCP_OK && a[0][0][1] == 50u && read_lane(1, 0, a[0]) == JCP_OK && a[0][0][1] == 51u);
      CHECK(read_lane(2, 0, a[0]) == JCP_OK && read_lane(PLAYING, 0, b[0]) == JCP_OK && !memcmp(a[0], b[0], sizeof a[0]) && a[0][0][1] == 77u); }
    /* A stream that a switch interrupts ends with BUSY instead of going on. */
    { uint8_t q[4] = {0, 0x7F, 0, 0}; const uint8_t *w; uint8_t m[160]; uint32_t n, tries = 0u;
      record d = {1, 60, 100, 0, 0, 0, 0, 0, 0, 0};
      for (s = 0u; s < 16u; ++s) CHECK(write_steps(0, 4, s, 1, d) == JCP_OK);     /* pattern 0: more than one part */
      while (jcp_host_notice_take(&w)) { }
      CHECK(request(0x36, q, 4) == JCP_OK && (reply[1] & 1u));
      assert(br_ps_runtime_queue(1));             /* a switch is queued before the next part goes out (a request would end the stream) */
      while (!(n = jcp_host_notice_take(&w)) && tries++ < 50u) ui_tick();
      CHECK(n); if (n) { (void)jcp_unpack7(w + 4, n - 5u, m, sizeof m); CHECK(m[3] == 0x36u && m[6] == JCP_BUSY && (((uint32_t)m[4] | (uint32_t)m[5] << 8) == 1u)); }
      wait_bar();
      CHECK(br_ps_state.active == 1u && bar_note == 51u); }
    button(BTN_PLAY); steps(20);
    CHECK(!br_playing);
    puts("queued switch: BUSY until the bar line, then the written pattern plays");

    /* 5. The same writes give the same pattern, stored or live. Pattern 7 is made by selecting it (a copy of 2);
     *    the same requests then go to 7 (live, the old request without a pattern byte) and to 2 (stored). Every
     *    per-step result and every field of the two patterns must be equal. */
    select_stopped(2); select_stopped(7);
    { static uint8_t recs[50 * JCP_STEP_BYTES]; uint8_t live_result[50]; uint32_t n = 0u, same = 1u;
      for (unsigned round = 0; round < 400u; ++round) {
          unsigned first = rnd() % BR_STEPS, count = 1u + rnd() % 50u; uint32_t rl, rs;
          k = rnd() % 7u; if (first + count > BR_STEPS) count = BR_STEPS - first;
          for (unsigned i = 0; i < count; ++i) random_record(k, recs + i * JCP_STEP_BYTES);
          rl = write_steps(LIVE, k, first, count, recs); memcpy(live_result, reply + 2, count);
          rs = write_steps(2, k, first, count, recs);
          if (rl != JCP_OK || rs != JCP_OK || memcmp(live_result, reply + 2, count)) same = 0u;
          n += count;
      }
      CHECK(same);
      CHECK(read_pattern(LIVE, a) == JCP_OK && read_pattern(7, c) == JCP_OK && read_pattern(2, b) == JCP_OK);
      CHECK(!memcmp(a, b, sizeof a) && !memcmp(a, c, sizeof a));
      assert(!br_pattern_snapshot_capture(&twin));
      select_stopped(2);
      assert(!br_pattern_snapshot_capture(&after));
      CHECK(!memcmp(&twin, &after, sizeof twin));
      CHECK(read_pattern(LIVE, b) == JCP_OK && !memcmp(a, b, sizeof a));
      printf("stored and live writes agree: %u steps sent to both, every field equal\n", n); }
    mark_pattern(2); mark_pattern(7); select_stopped(0);       /* small again: the store has room */

    /* 5b. A drum step's own sound shares byte 7 with its retriggers (random_record sends retriggers only). Pattern 1
     *     is the active one, pattern 2 the stored one, with a different sound at every step. Each reads back as sent;
     *     a write to one leaves the other as it was; both survive a switch, which encodes one and decodes the other. */
    { static record drums[2][BR_DRUM_LANES][BR_STEPS]; unsigned l;
      memset(drums, 0, sizeof drums);
      select_stopped(1);
      for (l = 0u; l < BR_DRUM_LANES; ++l) for (s = 0u; s < 16u; ++s) for (k = 0u; k < 2u; ++k) sound_record(1u + k, l, s, drums[k][l][s]);
      for (l = 0u; l < BR_DRUM_LANES; ++l) {
          CHECK(write_steps(LIVE, BR_SYNTH_PARTS + l, 0, 16, drums[0][l][0]) == JCP_OK && reply_n == 18u);
          for (s = 0u; s < 16u; ++s) CHECK(reply[2 + s] == JCP_OK && br_seq_kit_retrig[s][l] == drums[0][l][s][7]);
      }
      assert(!br_pattern_snapshot_capture(&before));
      for (l = 0u; l < BR_DRUM_LANES; ++l) {
          CHECK(write_steps(2, BR_SYNTH_PARTS + l, 0, 16, drums[1][l][0]) == JCP_OK && reply_n == 18u);
          for (s = 0u; s < 16u; ++s) CHECK(reply[2 + s] == JCP_OK);
      }
      assert(!br_pattern_snapshot_capture(&after));
      CHECK(!memcmp(&before, &after, sizeof before));           /* stored writes: no active field changed */
      check_drums(LIVE, drums[0]); check_drums(PLAYING, drums[0]); check_drums(1, drums[0]); check_drums(2, drums[1]);

      /* One step in each: only the sound changes, then only the retriggers, then the step goes off and takes its
       * sound with it. After every write both patterns are read whole. */
      for (k = 0u; k < 2u; ++k) for (unsigned edit = 0u; edit < 3u; ++edit) {
          uint8_t *r = drums[k][2][5];
          if (edit == 0u) r[7] ^= 0xC0u; else if (edit == 1u) r[7] ^= 0x3Fu; else memset(r, 0, JCP_STEP_BYTES);
          CHECK(write_steps(k ? 2u : LIVE, BR_SYNTH_PARTS + 2u, 5, 1, r) == JCP_OK && reply[2] == JCP_OK);
          check_drums(1, drums[0]); check_drums(2, drums[1]);
      }

      select_stopped(2);                                        /* 2 is now live, 1 stored */
      for (l = 0u; l < BR_DRUM_LANES; ++l) for (s = 0u; s < BR_STEPS; ++s) CHECK(br_seq_kit_retrig[s][l] == drums[1][l][s][7]);
      check_drums(LIVE, drums[1]); check_drums(1, drums[0]);
      select_stopped(1);
      check_drums(LIVE, drums[0]); check_drums(2, drums[1]);
      mark_pattern(1); mark_pattern(2); select_stopped(0); }    /* as section 5 left them */
    puts("drum sounds: each step's own sound and its retriggers, active and stored, apart and through a switch");

    /* 6. Refusals, and requests of the wrong length. */
    { record one = {1, 60, 100, 16, 0, 0, 0, 0, 0, 0}; uint8_t q[6] = {0, 0, 0, 1, FM1_PATTERN_COUNT, 0}, sq[4] = {FM1_PATTERN_COUNT, 0x7F, 0, 0};
      br_pattern_snapshot *lent_live, *lent_stage; uint8_t *lent_scratch; size_t lent_n; uint32_t page = br_ui.page;
      CHECK(request(0x30, q, 5) == JCP_BAD_ARGUMENT && request(0x30, q, 6) == JCP_BAD_LENGTH && request(0x36, sq, 4) == JCP_BAD_ARGUMENT);
      CHECK(write_steps(FM1_PATTERN_COUNT, 0, 0, 1, one) == JCP_BAD_ARGUMENT && pattern_info(FM1_PATTERN_COUNT) == JCP_BAD_ARGUMENT);
      CHECK(write_steps(254, 0, 0, 1, one) == JCP_BAD_ARGUMENT);
      CHECK(read_lane(5, 0, a[0]) == JCP_NOT_AVAILABLE && sparse(5, b, &parts) == JCP_NOT_AVAILABLE);   /* never used */
      br_ui.step_edit_active = 1u; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u;           /* a hand on a step */
      CHECK(br_seq_step_edit() && write_steps(1, 0, 0, 1, one) == JCP_BUSY && read_lane(1, 0, a[0]) == JCP_OK);
      br_ui.step_edit_active = 0u; br_ui.page = page;
      assert(br_quiescent_transaction_begin() && br_ps_host_workspace_acquire(&lent_live, &lent_stage, &lent_scratch, &lent_n));   /* a project load or save */
      CHECK(read_lane(1, 0, a[0]) == JCP_BUSY && write_steps(1, 0, 0, 1, one) == JCP_BUSY);
      br_ps_host_workspace_release(); br_quiescent_transaction_end();
      CHECK(read_lane(1, 0, a[0]) == JCP_OK && a[0][0][1] == 51u);
      CHECK(pub.writer_slot == BR_PATTERN_IRQ_NO_SLOT && pub.free_mask == 1u); }      /* every claim of the staging slot was given back */
    puts("refusals: pattern out of range, never used, a hand on a step, a project transaction");

    /* 7. A write makes a pattern that was never used: no steps but the ones written, the playing pattern's track
     *    lengths and speeds. A write with no step taken makes nothing. PATTERN_INFO with a pattern tells both. */
    { record one = {1, 64, 90, 8, 0, 0, 0, 3, 7, 0}, bad = {1, 200, 90, 8, 0, 0, 0, 0, 0, 0}; uint32_t on = 0u;
      br_part[1].length = 32u; br_part[2].division = 2u;
      CHECK(pattern_info(5) == JCP_OK && reply_n == 18u && reply[5] == 0u && reply[6] == 0u);
      CHECK(write_steps(8, 1, 3, 1, bad) == JCP_OK && reply[2] == JCP_BAD_ARGUMENT && !(used_mask() >> 8 & 1u));
      CHECK(write_steps(5, 1, 3, 1, one) == JCP_OK && reply[2] == JCP_OK && (used_mask() >> 5 & 1u) && br_ps_state.used == used_mask());
      CHECK(read_pattern(5, a) == JCP_OK && !memcmp(a[1][3], one, sizeof one));
      for (k = 0u; k < 7u; ++k) for (s = 0u; s < BR_STEPS; ++s) on += a[k][s][0] & 1u;
      CHECK(on == 1u);
      CHECK(pattern_info(5) == JCP_OK && reply[5] == 1u && reply[6] == 16u && reply[7] == 32u && reply[8] == 16u && reply[9] == 16u &&
            reply[10] == 1u && reply[11] == 1u && reply[12] == 2u && reply[13] == 1u);
      CHECK(pattern_info(0) == JCP_OK && reply[1] == 0u && reply[5] == 1u && reply[7] == 32u && reply[12] == 2u);     /* the active one: the live values */
      CHECK(pattern_info(1) == JCP_OK && reply[5] == 1u && reply[7] == 16u && reply[12] == 1u);
      br_part[1].length = 16u; br_part[2].division = 1u;
      select_stopped(5);                          /* and it is an ordinary pattern */
      CHECK(read_pattern(LIVE, b) == JCP_OK && !memcmp(a, b, sizeof a) && br_part[1].length == 32u && br_part[2].division == 2u);
      select_stopped(0); }
    puts("create: a write makes a pattern that was never used");

    /* 8. A full store. Patterns that do not compress are written until one is refused with FULL: that pattern is
     *    as it was, the store is within the limit, and pattern switches (which need room for the pattern being left)
     *    still work, stopped and on the bar line. */
    { static uint8_t recs[50 * JCP_STEP_BYTES]; uint32_t full = 0u, bytes, limit, target = 0u;
      for (unsigned p = 3u; p < FM1_PATTERN_COUNT && !full; ++p) {
          if (p == 5u || p == 7u) continue;
          for (k = 0u; k < 7u && !full; ++k) for (s = 0u; s < BR_STEPS && !full; s += 32u) {
              uint32_t r, had = (br_ps_state.used >> p & 1u) && read_pattern(p, a) == JCP_OK;
              for (unsigned i = 0; i < 32u; ++i) { do random_record(k, recs + i * JCP_STEP_BYTES); while (!(recs[i * JCP_STEP_BYTES] & 1u) || recs[i * JCP_STEP_BYTES + 1] > 127u || recs[i * JCP_STEP_BYTES + 5] >= BR_STEP_COND_COUNT || recs[i * JCP_STEP_BYTES + 9] > 31u); }
              r = write_steps(p, k, s, 32, recs);
              if (r == JCP_FULL) {
                  full = 1u; target = p; CHECK(reply_n == 1u);
                  if (had) { CHECK(read_pattern(p, b) == JCP_OK && !memcmp(a, b, sizeof a)); }
                  else CHECK(!(used_mask() >> p & 1u));
              } else CHECK(r == JCP_OK);
          }
      }
      CHECK(full);
      CHECK(pattern_info(0) == JCP_OK);
      bytes = (uint32_t)reply[14] | (uint32_t)reply[15] << 8; limit = (uint32_t)reply[16] | (uint32_t)reply[17] << 8;
      CHECK(limit == sizeof owner_arena - sizeof owner_codec && bytes <= limit && bytes > limit - 600u);
      CHECK(br_pattern_bank_verify(&bank) == BR_BANK_OK);
      /* a step turned off makes a pattern no larger: taken even now */
      { record off = {0}; CHECK(write_steps(1, 0, 0, 1, off) == JCP_OK && read_lane(1, 0, a[0]) == JCP_OK && a[0][0][0] == 0u);
        { record on = {1, 51, 100, 16, 0, 0, 0, 0, 0, 0}; uint32_t r = write_steps(1, 0, 0, 1, on); CHECK(r == JCP_OK || r == JCP_FULL); if (r == JCP_FULL) { CHECK(write_steps(3, 6, 0, 1, off) == JCP_OK && write_steps(3, 6, 1, 1, off) == JCP_OK); (void)write_steps(1, 0, 0, 1, on); } } }
      select_stopped(3); select_stopped(0);
      button(BTN_PLAY); steps(8);
      CHECK(br_playing && pattern_select(1) == JCP_OK); ui_tick();
      CHECK(br_ps_state.queued == 1u);
      wait_bar();
      CHECK(br_ps_state.active == 1u && br_playing);
      button(BTN_PLAY); steps(20);
      printf("full store: pattern %u refused with FULL at %u of %u bytes, nothing changed, switches still work\n", target + 1u, bytes, limit); }

    test_playing_notices();
    printf("%s: %d checks, %d failed\n", failures ? "FAILED" : "jcp any pattern ok", checks, failures);
    return failures ? 1 : 0;
}
