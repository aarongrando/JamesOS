/* Check cold reservations, guarded synth pairs and immediate warm starts. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>

#ifdef BR_EXPECT_COLD_PAIR
_Static_assert(BR_COLD_SYNTH_PAIR == BR_EXPECT_COLD_PAIR, "unexpected paired-start setting");
#endif

void plaits_test_metadata(const void *state, uint32_t words[9]);
static void setup(void)
{
    br_app_init(); fm1_ms = 2000u;
    for (uint32_t p = 0u; p < BR_SYNTH_PARTS; ++p) br_load_preset(p, BR_FIRST_PLAITS + p);
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    for (uint32_t p = 0u; p < BR_PARTS; ++p) {
        br_snapshot(p); br_select_mode(p); br_build_effective(p);
        br_quiet_part[p] = 1u;                       /* as after a few seconds of silence */
    }
}
static int started(uint32_t p) { return br_env[p].stage != BR_ENV_OFF; }

/* Three synth tracks play, are released, rest for gap_ms of real rendered blocks, and play the same step again.
 * Returns how many of the three started in the same block. A part is cold for the stagger exactly when today's
 * window (3 s for these engines) has passed since its release, whether or not the shortened warm-keep window
 * (FM1_PLAITS_WARM_KEEP_TABLE) stopped its rendering meanwhile. */
static uint32_t rest_then_chord(uint32_t gap_ms)
{
    static int32_t bus[BR_PARTS][BR_BLOCK];
    uint32_t p, b, blocks, now = 0u, w[9];
    setup();
    plaits_test_metadata(br_dsp[0].plaits, w);          /* a fresh engine holds 3 s of quiet: the rate it was built for */
    blocks = (uint32_t)((uint64_t)gap_ms * (w[6] / 3u) / 1000u / BR_BLOCK);
    for (p = 0u; p < 3u; ++p) br_start_note(p, 60 + p, 100, 0);
    for (b = 0u; b < 6u; ++b) br_engine_render(bus, BR_BLOCK);          /* all three sound (staggered halves) */
    for (p = 0u; p < 3u; ++p) assert(started(p));
    for (p = 0u; p < 3u; ++p) br_release_note(p, 60 + p);
    for (b = 0u; b < blocks; ++b) br_engine_render(bus, BR_BLOCK);
    for (p = 0u; p < 3u; ++p) if (gap_ms >= 3000u) assert(br_env[p].stage == BR_ENV_OFF);
    for (p = 0u; p < 3u; ++p) br_start_note(p, 64 + p, 100, 0);
    for (p = 0u; p < 3u; ++p) if (started(p) && br_env[p].stage != BR_ENV_OFF && !br_deferred_start[p].valid) ++now;
    return now;
}

/* Check dispatch and the first nonzero sample independently. Each of these
 * patches should reach its track bus in the same block as the note. */
static void cold_sequence(uint32_t voices, uint32_t room, uint32_t kit)
{
    static const uint8_t model[] = {0u, 9u, 17u};
    static int32_t bus[BR_PARTS][BR_BLOCK];
    uint32_t starts[BR_SYNTH_PARTS] = {0}, at[BR_SYNTH_PARTS] = {0};
    uint32_t first[BR_SYNTH_PARTS];
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) first[p] = UINT32_MAX;
    uint32_t pair = BR_COLD_SYNTH_PAIR && room == 7u && !kit;
    setup();
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        if (p < BR_SYNTH_PARTS) {
            br_load_preset(p, BR_FIRST_PLAITS + model[p]);
            plaits_prepare_model(br_dsp[p].plaits, model[p]);
        }
        for (uint32_t s = 0; s < BR_STEPS; ++s) br_part[p].step[s] = 0u;
        if (p < voices) {
            br_part[p].step[0] = BR_NOTE_STEP(60u + p, 100u);
            br_seq_synth_velocity[p][0] = br_seq_synth_note[p][0] = 255u;
            br_seq_synth_length[p][0] = 8u;
            br_seq_synth_condition[p][0] = br_seq_synth_micro[p][0] = 0u;
        } else if (kit && p == BR_DRUM_PART) {
            br_part[p].step[0] = 1u;
            br_seq_kit_velocity[0][0] = 100u;
        }
    }
    br_playing = 0u;
    for (uint32_t b = 0; b < 8u; ++b) {
        br_chord_voice_room = BR_CHORD_ROOM(room, 0u, 0x8000u + 6u * b);
        if (b == 3u) br_playing = 1u;
        br_engine_render(bus, BR_BLOCK);
        for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) {
            if (br_model_note[p]) {
                assert(b >= 3u);
                ++starts[p];
                at[p] = (b - 3u) * BR_BLOCK;
            }
            if (first[p] != UINT32_MAX) continue;
            for (uint32_t i = 0; i < BR_BLOCK; ++i) if (bus[p][i]) {
                assert(b >= 3u);
                first[p] = (b - 3u) * BR_BLOCK + i;
                break;
            }
        }
    }
    printf("cold sequencer, room %u, kit %u, starts (frames):", room, kit);
    for (uint32_t p = 0; p < voices; ++p) printf(" %u", at[p]);
    printf(", first samples:");
    for (uint32_t p = 0; p < voices; ++p) printf(" %u", first[p]);
    printf("\n");
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) {
        assert(starts[p] == (p < voices));
        if (p < voices) {
            assert(at[p] == (p - (p && pair)) * BR_BLOCK);
            assert(first[p] >= at[p] && first[p] - at[p] < BR_BLOCK);
        } else assert(first[p] == UINT32_MAX);
    }
#if BR_CHORD_VOICE
    uint32_t words[BR_CHORD_DIAG_WORDS];
    br_chord_voice_snapshot(words);
    assert((words[12] >> BR_SYNTH_PARTS) == 0u);  /* lender mask only */
#endif
    br_playing = 0u;
}

#if BR_COLD_SYNTH_PAIR
/* The same shared reservation queue serves live notes, the kit and chord voices. */
static void pair_ready(void)
{
    setup();
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) {
        br_load_preset(p, BR_FIRST_PLAITS);
        br_snapshot(p); br_select_mode(p); br_build_effective(p);
        plaits_prepare_model(br_dsp[p].plaits, 0u);
        br_model_note[p] = 0u;
    }
    br_chord_voice_room = BR_CHORD_ROOM(7u, 0u, 0x8004u);
    br_chord_room_stamp = 0xfffeu;
    br_chord_overruns_seen = 0u;
    br_start_half = UINT32_MAX - 1u;
    br_start_next_free = br_start_half;
    br_take_events();
}
static void pair_guards(void)
{
    for (uint32_t k = 0; k < 13u; ++k) {
        pair_ready();
        switch (k) {
        case 0: br_chord_voice_room = 7u; break;    /* no real room reading */
        case 1: br_chord_room_stamp = 0x8004u; break;
        case 2: br_chord_room_stamp = 0xffebu; break;
        case 3: br_chord_voice_room = BR_CHORD_ROOM(7, 1, 0x8004u); break;
        case 4: br_chord_shed_wait = 1u; break;
        case 5: br_chord_voice[0].part = 1u; break;
        case 6: br_quiet_part[2] = 0u; break;
        case 7: br_cached_mod[1].target = BR_TARGET_MODEL; br_cached_mod[1].amount = 32; break;
        case 8: br_effective_sound[0].preset = br_cached_sound[0].preset = BR_FIRST_PLAITS + 20;
                plaits_prepare_model(br_dsp[0].plaits, 20u); break;
        case 9: plaits_prepare_model(br_dsp[1].plaits, 9u); break;
        case 10: br_quiet_part[BR_DRUM_PART] = 0u; break;
        }
        br_start_note(0, 60, 100, 0);
        br_start_note(1, 64, 100, 0);
        if (k == 11u) br_start_note(BR_DRUM_PART, 36, 100, 0);
        if (k == 12u) br_start_note(0, 61, 100, 0);
        br_try_cold_pair();
        assert(started(0) && !started(1));
        br_take_events();
        assert(started(1));
    }
    /* An old reservation due now must not count as this block's first cold start. */
    pair_ready();
    br_start_note(0, 60, 100, 0);
    br_start_note(1, 64, 100, 0);
    br_take_events();
    br_start_note(2, 67, 100, 0);
    br_try_cold_pair();
    assert(started(1) && !started(2));

    pair_ready();
    br_start_note(2, 67, 100, 0);
    br_start_note(0, 60, 100, 0);
    br_start_note(1, 64, 100, 0);
    br_try_cold_pair();
    assert(started(2) && started(0) && !started(1));
    assert(br_start_next_free == 1u && br_deferred_start[1].due == 0u);
    br_start_note(BR_DRUM_PART, 36, 100, 0);
    br_take_events();
    assert(started(1) && !started(BR_DRUM_PART));
    br_take_events();
    assert(started(BR_DRUM_PART));
}
#endif

int main(void)
{
    assert(host_init_resources());
#if BR_COLD_SYNTH_PAIR
    pair_guards();
#endif
    cold_sequence(2, 7, 0);
    cold_sequence(3, 7, 0);
    cold_sequence(3, 6, 0);
    cold_sequence(3, 7, 1);
    {
        static const uint32_t gaps[] = {100u, 300u, 1000u, 2500u, 3500u};
        uint32_t i;
        for (i = 0u; i < 5u; ++i) {
            uint32_t now = rest_then_chord(gaps[i]);
            printf("rest %u ms: %u of 3 start in the same block\n", gaps[i], now);
            /* inside today's window nothing is staggered; past it the second and third wait, as today */
            assert(gaps[i] < 3000u ? now == 3u : now == 1u);
        }
    }
    /* Three cold synth voices start one per half; the first is immediate. */
    setup();
    br_start_note(0, 60, 100, 0); br_start_note(1, 60, 100, 0); br_start_note(2, 60, 100, 0);
    assert(started(0) && !started(1) && !started(2));
    br_take_events(); assert(started(1) && !started(2));
    br_take_events(); assert(started(2));

    /* A warm voice retriggers immediately and takes no stagger slot. */
    br_start_note(0, 64, 100, 0);
    assert(!br_deferred_start[0].valid && started(0));

    /* A cold kit start takes a slot like a cold synth voice, and lanes struck together join it. */
    setup();
    br_start_note(0, 60, 100, 0); br_start_note(1, 60, 100, 0);
    br_start_note(BR_DRUM_PART, 36, 100, 0); br_start_note(BR_DRUM_PART, 38, 100, 0);
    assert(started(0) && !started(1) && !started(BR_DRUM_PART));
    br_take_events(); assert(started(1) && !started(BR_DRUM_PART));
    br_take_events(); assert(started(BR_DRUM_PART));
    for (uint32_t i = 0u; i < BR_DEFERRED_KIT_NOTES; ++i) assert(!br_deferred_kit[i].valid);

    /* With no other cold start waiting, a cold kit start is immediate, and so are its other lanes. */
    setup();
    br_start_note(BR_DRUM_PART, 36, 100, 0); assert(started(BR_DRUM_PART));
    br_start_note(BR_DRUM_PART, 46, 100, 0);
    for (uint32_t i = 0u; i < BR_DEFERRED_KIT_NOTES; ++i) assert(!br_deferred_kit[i].valid);

    /* A warm kit (not quiet) starts at once even when synth starts are waiting. */
    setup(); br_quiet_part[BR_DRUM_PART] = 0u;
    br_start_note(0, 60, 100, 0); br_start_note(1, 60, 100, 0);
    br_start_note(BR_DRUM_PART, 36, 100, 0);
    assert(started(BR_DRUM_PART) && !started(1));

    /* Stopping the kit drops its waiting notes. */
    setup();
    br_start_note(0, 60, 100, 0); br_start_note(BR_DRUM_PART, 36, 100, 0);
    br_stop_part(BR_DRUM_PART);
    br_take_events(); br_take_events();
    assert(!started(BR_DRUM_PART));

    /* A release flushes the deferred start first, so the note is not lost. */
    setup();
    br_start_note(0, 60, 100, 0); br_start_note(1, 60, 100, 0);
    br_release_note(1, 60);
    assert(!br_deferred_start[1].valid && started(1));

    /* Stopping a part drops its pending start. */
    setup();
    br_start_note(0, 60, 100, 0); br_start_note(1, 60, 100, 0);
    br_stop_part(1);
    br_take_events(); br_take_events();
    assert(!started(1));

    /* A cold start after the window has passed is admitted at once. */
    setup();
    br_start_note(0, 60, 100, 0);
    br_take_events(); br_take_events(); br_take_events();
    br_stop_part(0);
    br_load_preset(1, BR_FIRST_PLAITS + 1); br_snapshot(1); br_select_mode(1); br_build_effective(1);
    br_start_note(1, 60, 100, 0);
    assert(started(1));
    printf("cold stagger: one reservation per half without measured room, kit lanes together\n");
    return 0;
}
