/* SPDX-License-Identifier: GPL-3.0-only */
/* Parameter locks in a project: the live pattern's and a stored pattern's locks go through capture, export, encode,
 * decode, session restore and adopt (the calls pattern_project_adapter.c makes, in its order), then play. Also: each
 * pattern has its own locks, also when patterns change in play, and a pattern from older firmware has none. */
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
static FILE *audio;
static void step(void)
{
    int32_t out[BR_BLOCK * 2u] = {0};
    assert(app_audio(out, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
    assert(!br_pattern_host_error);
    if (audio) assert(fwrite(out, sizeof out, 1, audio) == 1);
    ui_tick();
}
static void steps(unsigned n) { while (n--) step(); }
static void select_stopped(unsigned k)
{
    assert(!br_playing && br_quiescent_transaction_begin());
    assert(br_ps_select(k));
    br_quiescent_transaction_end();
}


static _Alignas(8) uint8_t session[FM1_PROJECT_SESSION], loaded_session[FM1_PROJECT_SESSION], work_session[FM1_PROJECT_SESSION], bind_scratch[FM1_PROJECT_SESSION + 64u];
static uint8_t packed[FM1_PROJECT_RECORD_MAX], wire[60000], arena[20000], work_arena[60000];
static _Alignas(8) br_pattern_snapshot live, loaded, work_pattern;
static br_pattern_bank bank, loaded_bank;
static fm1_pattern_song song, loaded_song;

static uint32_t count(const void *t)
{
    const uint32_t *w = t; uint32_t i, n = 0u;
    if (w[BR_PLOCK_MAX] != BR_PLOCK_MAGIC) return 0u;
    for (i = 0u; i < BR_PLOCK_MAX; ++i) n += w[i] != 0xffffffffu;
    return n;
}
static uint32_t value(uint32_t part, uint32_t slot) { return *br_plock_field(&br_part[part].sound, part, slot); }
static int session_ok(const uint8_t *p, size_t n, void *ctx) { return br_pattern_session_validate(p, n, ctx); }
/* play until `part` has passed `step` */
static void play_to(uint32_t part, uint32_t step_at)
{
    unsigned i; for (i = 0u; i < 4000u && br_step_pos[part] != step_at; ++i) step();
    CHECK(i < 4000u); steps(2);
}
static void stop(void) { if (br_playing) button(BTN_PLAY); steps(4); CHECK(!br_playing); }

/* A v23 project shared by both products. Each lane plays all four sounds, with three
 * alternate sounds on individual hits. The two patterns have different chord roots. */
static void music(unsigned pattern)
{
    volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
    for (unsigned lane = 0; lane < BR_DRUM_LANES; ++lane) {
        int i = (int)lane;
        kit->drum_voice_mask = br_drum_set_lane_choice(kit->drum_voice_mask, lane, 3u-lane);
        kit->drum_lane_tune = br_drum_set_lane_shape(kit->drum_lane_tune, lane, 16*i-24);
        kit->drum_lane_decay = br_drum_set_lane_shape(kit->drum_lane_decay, lane, 3*i-5);
        kit->drum_lane_tone = br_drum_set_lane_shape(kit->drum_lane_tone, lane, 5-3*i);
        for (unsigned beat = 0; beat < 4; ++beat) {
            unsigned at = 4*beat + lane, own = (beat+pattern) & 3u;
            br_part[BR_DRUM_PART].step[at] = 1u << lane;
            br_seq_kit_retrig[at][lane] = (uint8_t)(br_drum_step_code(3u-lane, own) << 6 | 9u);
            br_seq_kit_velocity[at][lane] = (uint8_t)(119u - 7u*lane);
        }
    }
    br_part[0].step[0] = BR_NOTE_STEP(48u + pattern*5u, 100) | 4u | (7u << 5u) | (11u << 10u);
    br_seq_synth_velocity[0][0] = 100;
    for (unsigned k = 0; k < 7; ++k) br_midi_channel_set(k, (uint8_t)(8u+k));
    br_master.fx.filter = 102u;
}
static void check_music(unsigned pattern)
{
    const volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
    uint8_t notes[4];
    CHECK(br_step_chord_notes(0, 0, notes) == 4u);
    for (unsigned i = 0; i < 4; ++i) {
        static const uint8_t chord[] = {48,52,55,59};
        CHECK(notes[i] == chord[i] + pattern*5u);
        unsigned lane = i;
        CHECK(br_drum_lane_choice(kit->drum_voice_mask, lane) == 3u-lane);
        CHECK(br_drum_lane_shape(kit->drum_lane_tune, lane) == (int)i*16-24);
        CHECK(br_drum_lane_shape(kit->drum_lane_decay, lane) == (int)i*3-5);
        CHECK(br_drum_lane_shape(kit->drum_lane_tone, lane) == 5-(int)i*3);
        for (unsigned beat = 0; beat < 4; ++beat) {
            unsigned at = 4*beat + lane;
            uint8_t packed = br_seq_kit_retrig[at][lane];
            CHECK(BR_STEP_HIT(br_part[BR_DRUM_PART].step[at]) == (1u << lane));
            CHECK(br_seq_kit_velocity[at][lane] == 119u - 7u*lane);
            CHECK((packed & 63u) == 9u && br_drum_step_choice(3u-lane, packed) == ((beat+pattern) & 3u));
        }
    }
    for (unsigned k = 0; k < 7; ++k) CHECK(br_midi_channels[k] == 8u+k);
    CHECK(br_master.fx.filter == 102u);
}

int main(int argc, char **argv)
{
    assert(argc == 1 || (argc == 3 && !strcmp(argv[1], "--export")) ||
           (argc == 4 && !strcmp(argv[1], "--play")));
    static uint8_t table[2][256];
    fm1_project_work work;
    size_t len = 0u;
    br_app_init(); fm1_ms = 2000; br_bpm = 240;
    for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) br_load_preset(p, BR_FIRST_PLAITS);
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    assert(br_pattern_session_bind(bind_scratch, sizeof bind_scratch));
    assert(br_quiescent_transaction_begin());
    assert(br_ps_host_init(owner_arena, sizeof owner_arena, &owner_live, &owner_work, 0, owner_codec, sizeof owner_codec, owner_quiet, 0));
    assert(br_ps_runtime_bind(&pub, &owner_work, 0, 0));
    br_quiescent_transaction_end();
    assert(fm1_arr_set_mode(&br_ps_state, FM1_SONG_MODE_PATTERN) == FM1_ARR_OK);

    /* Pattern 1: locks on tracks 1, 3 and the kit, a signed one among them. Pattern 2: one other lock. */
    br_part[0].length = br_part[2].length = br_part[BR_DRUM_PART].length = 16u;
    CHECK(br_plock_put(BR_PLOCK_LIVE, BR_PLOCK_KEY(0u, 2u), 4u, 21u));
    CHECK(br_plock_put(BR_PLOCK_LIVE, BR_PLOCK_KEY(0u, 6u), 6u, (uint32_t)-40));
    CHECK(br_plock_put(BR_PLOCK_LIVE, BR_PLOCK_KEY(2u, 5u), 0u, 99u));
    CHECK(br_plock_put(BR_PLOCK_LIVE, BR_PLOCK_KEY(BR_DRUM_PART, 3u), 3u, 77u));
    music(0);
    memcpy(table[0], (const void *)br_seq_kit_note, 256u);
    select_stopped(1);
    CHECK(!memcmp(table[0], (const void *)br_seq_kit_note, 256u));   /* a new pattern starts as a copy of the last, locks too */
    br_plock_clear(BR_PLOCK_LIVE, 0u, 0u); CHECK(count(BR_PLOCK_LIVE) == 0u);
    br_part[0].length = 16u;
    CHECK(br_plock_put(BR_PLOCK_LIVE, BR_PLOCK_KEY(0u, 4u), 4u, 111u));
    music(1);
    memcpy(table[1], (const void *)br_seq_kit_note, 256u);
    select_stopped(0);
    CHECK(!memcmp(table[0], (const void *)br_seq_kit_note, 256u));
    select_stopped(1); CHECK(!memcmp(table[1], (const void *)br_seq_kit_note, 256u)); select_stopped(0);
    puts("patterns: each keeps its own locks");

    /* SAVE */
    work = (fm1_project_work){ .compressed = packed, .compressed_capacity = sizeof packed, .pattern = &work_pattern, .session = work_session, .arena = work_arena, .arena_capacity = sizeof work_arena };
    assert(br_quiescent_transaction_begin());
    CHECK(br_pattern_session_capture(session, sizeof session));
    CHECK(br_ps_host_export(&bank, &live, &song));
    CHECK(fm1_project_encode(session, &bank, &live, &song, session_ok, 0, &work, wire, sizeof wire, &len) == FM1_PROJECT_OK);
    br_quiescent_transaction_end();

    /* Optional peer exchange for check_project_interop.py. Use the actual project bytes from the other build. */
    if (argc == 3) {
        FILE *f = fopen(argv[2], "wbx");
        assert(f && fwrite(wire, 1, len, f) == len && !fclose(f));
        printf("%s exported %zu project bytes\n", BR_PRODUCT_NAME, len);
    } else if (argc == 4) {
        FILE *f = fopen(argv[2], "rb");
        memset(wire, 0, sizeof wire);
        assert(f);
        len = fread(wire, 1, sizeof wire, f);
        assert(len && feof(f) && !ferror(f) && !fclose(f));
        audio = fopen(argv[3], "wbx");
        assert(audio);
    }

    /* everything is lost: both patterns without locks, other values on the knobs */
    br_plock_clear(BR_PLOCK_LIVE, 0u, 0u); CHECK(count(BR_PLOCK_LIVE) == 0u);
    select_stopped(1); br_plock_clear(BR_PLOCK_LIVE, 0u, 0u); select_stopped(0);
    CHECK(count(BR_PLOCK_LIVE) == 0u);

    br_part[0].step[0] = 0;
    br_part[BR_DRUM_PART].sound.drum_voice_mask = 0;
    br_master.fx.filter = 0;
    for (unsigned k = 0; k < 7; ++k) br_midi_channel_set(k, 0);

    /* LOAD */
    assert(br_quiescent_transaction_begin());
    CHECK(fm1_project_decode(wire, len, session_ok, 0, &work, loaded_session, &loaded_bank, arena, sizeof arena, &loaded, &loaded_song) == FM1_PROJECT_OK);
    CHECK(br_ps_host_can_adopt_copy(&loaded_bank, &loaded, &loaded_song));
    CHECK(br_pattern_session_restore(loaded_session, sizeof loaded_session));
    CHECK(br_ps_host_adopt_copy(&loaded_bank, &loaded, &loaded_song));
    br_quiescent_transaction_end();
    CHECK(count(BR_PLOCK_LIVE) == 4u && !memcmp(table[0], (const void *)br_seq_kit_note, 256u));
    check_music(0);
    select_stopped(1); CHECK(count(BR_PLOCK_LIVE) == 1u && !memcmp(table[1], (const void *)br_seq_kit_note, 256u));
    check_music(1); select_stopped(0);
    check_music(0);
    puts("project: the playing pattern's and a stored pattern's locks come back byte for byte");

    /* They play, and pattern 2's lock takes over when the pattern changes in play. */
    CHECK(value(0u, 4u) != 21u && value(2u, 0u) != 99u);
    button(BTN_PLAY); CHECK(br_playing);
    play_to(0u, 7u);
    CHECK(value(0u, 4u) == 21u && (int32_t)value(0u, 6u) == -40 && value(2u, 0u) == 99u && value(BR_DRUM_PART, 3u) == 77u);
    CHECK(br_ps_runtime_queue(1));
    { unsigned i; for (i = 0u; i < 4000u && br_ps_state.active != 1u; ++i) step(); CHECK(i < 4000u); }
    play_to(0u, 7u);
    CHECK(value(0u, 4u) == 111u);
    stop();
    if (audio) { assert(!fclose(audio)); audio = 0; }

    /* SAVE, LOAD and INIT stop the transport themselves and go on in the same pass of the app loop. A pattern that
     * was waiting for its bar line then must not refuse them. */
    for (unsigned waiting = 0u; waiting < 2u; ++waiting) {
        uint32_t active = br_ps_state.active, other = active ? 0u : 1u;
        button(BTN_PLAY); steps(20); CHECK(br_playing);
        if (waiting) CHECK(br_ps_runtime_queue(other) && br_ps_state.queued == other);
        steps(3);
        CHECK(br_stop_for_storage() && !br_playing);
        CHECK(br_ps_state.queued == FM1_PATTERN_NONE && br_ps_state.active == active);
        assert(br_quiescent_transaction_begin());
        CHECK(br_ps_host_can_reset());
        CHECK(br_ps_host_export(&bank, &live, &song));
        CHECK(br_ps_host_can_adopt_copy(&loaded_bank, &loaded, &loaded_song));
        br_quiescent_transaction_end();
        steps(4); CHECK(!br_playing && !br_pattern_irq_error());
    }
    puts("storage: a pattern waiting for the bar line does not refuse SAVE, LOAD or INIT");
    puts("play: loaded locks set their parameters, and follow a pattern change in play");

    /* A pattern of older firmware: drum voice numbers in these bytes, or 255. No locks, and none by accident. */
    for (unsigned i = 0u; i < 256u; ++i) ((volatile uint8_t *)br_seq_kit_note)[i] = (uint8_t)(i % 8u);
    { uint32_t before = value(0u, 4u), fired = br_plock_fired; button(BTN_PLAY); steps(400); stop();
      CHECK(br_plock_fired == fired && value(0u, 4u) == before); }
    printf("%s: parameter locks in projects and patterns (%d checks, %d failures)\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures != 0;
}
