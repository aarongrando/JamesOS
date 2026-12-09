/* SPDX-License-Identifier: GPL-3.0-only */
/* Experimental MODEL destination: real modulation, UI and session logic. */
#define DINGHY_HOST 1
#define BR_MODEL_MOD 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

int main(void)
{
    br_sound_t base, actual, expected;
    br_fx_config_t fx, actual_fx;
    br_mod_config_t cfg;
    br_mod_state_t state;
    int32_t pitch;
    br_app_init();
    br_preset_sound(BR_FIRST_PLAITS + 11u, &base);
    br_module_defaults(&cfg, &fx); br_mod_init(&state, 1u);
    cfg.lfo[0].wave = BR_WAVE_SQUARE; cfg.lfo[0].target = BR_TARGET_MODEL;
    cfg.lfo[0].depth = 127u;
    br_mod_effective(&state, &cfg, &base, &fx, 0, &actual, &actual_fx, &pitch);
    expected = base; expected.preset = BR_FIRST_PLAITS + BR_PLAITS_MODEL_COUNT - 1u;
    assert(!memcmp(&actual, &expected, sizeof actual) && !memcmp(&actual_fx, &fx, sizeof fx));
    state.phase[0] = 0x80000000u;
    br_mod_effective(&state, &cfg, &base, &fx, 0, &actual, &actual_fx, &pitch);
    expected.preset = BR_FIRST_PLAITS;
    assert(!memcmp(&actual, &expected, sizeof actual));
    cfg.lfo[0].depth = 0u;
    br_mod_effective(&state, &cfg, &base, &fx, 0, &actual, &actual_fx, &pitch);
    assert(!memcmp(&actual, &base, sizeof actual));
    assert(br_mod_target_supported(BR_FIRST_PLAITS, BR_TARGET_MODEL));
    assert(!br_mod_target_supported(BR_KIT_PLAITS, BR_TARGET_MODEL));
    br_ui.page = BR_PAGE_LFO; br_ui.screen[BR_PAGE_LFO] = 0u; br_ui.part = 0u;
    assert(br_target_ui_available(BR_TARGET_MODEL) && !strcmp(br_target_ui_name(BR_TARGET_MODEL), "MODEL"));
    br_ui.part = BR_DRUM_PART;
    assert(!br_target_ui_available(BR_TARGET_MODEL));
    br_part[0].mod.lfo[0].target = BR_TARGET_MODEL;
    static br_session_t saved;
    assert(br_capture(&saved));
    br_part[0].mod.lfo[0].target = BR_TARGET_OFF;
    assert(br_restore(&saved) && br_part[0].mod.lfo[0].target == BR_TARGET_MODEL);
    {
        static int32_t bus[BR_PARTS][BR_BLOCK];
        br_part[0].sound = base;
        br_part[0].sound.voice_mode = 1u;                  /* MONO: both notes on the track's own voice */
        br_part[0].mod.lfo[0].wave = BR_WAVE_SQUARE;
        br_part[0].mod.lfo[0].depth = 127u;
        br_part[0].mod.lfo[0].target = BR_TARGET_MODEL;
        br_part[0].revision += 2u;
        br_snapshot(0u); br_select_mode(0u);
        br_mod_state[0].phase[0] = 0u; br_build_effective(0u);
        br_engine_note_on(0u, 60u, 100u);      /* taken in the block, as every note is */
        br_engine_render(bus, BR_BLOCK);
        assert(plaits_active_engine(br_dsp[0].plaits) == (int32_t)BR_PLAITS_MODEL_COUNT - 1);
        /* The modulation moves the engine under the sounding note: the note keeps the engine it started on
         * (owner, 8 Dec 2026), and a new note would take the other (br_model_next). */
        br_mod_state[0].phase[0] = 0x80000000u;
        br_engine_render(bus, BR_BLOCK);
        assert(plaits_active_engine(br_dsp[0].plaits) == (int32_t)BR_PLAITS_MODEL_COUNT - 1);
        assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + BR_PLAITS_MODEL_COUNT - 1u);
        assert(br_model_next[0] == BR_FIRST_PLAITS);
        br_mod_state[0].phase[0] = 0x80000000u;
        br_engine_render(bus, BR_BLOCK);
        assert(plaits_active_engine(br_dsp[0].plaits) == (int32_t)BR_PLAITS_MODEL_COUNT - 1);
        /* The next note takes it, in the block it starts in. */
        br_mod_state[0].phase[0] = 0x80000000u; br_build_effective(0u);
        br_engine_note_on(0u, 62u, 100u);
        br_engine_render(bus, BR_BLOCK);
        assert(plaits_active_engine(br_dsp[0].plaits) == 0);
        assert(br_part[0].sound.preset == base.preset);
    }
    /* Tracks that sound nothing: one track's voice changes engine in a block. */
    for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) {
        br_model_mono_base[p] = br_model_mono_applied[p] = 255u;
        br_cached_sound[p].preset = BR_FIRST_PLAITS;
        br_effective_sound[p].preset = BR_FIRST_PLAITS + 18u;
        br_env[p].stage = BR_ENV_OFF; br_model_note[p] = 0u;
    }
    for (unsigned frame = 0; frame < BR_SYNTH_PARTS; ++frame) {
        unsigned changed = 0;
        for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) br_effective_sound[p].preset = BR_FIRST_PLAITS + 18u;
        br_model_mono_limit();
        for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p)
            changed += br_effective_sound[p].preset == BR_FIRST_PLAITS + 18u;
        assert(changed == frame + 1u);
        for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) assert(br_model_next[p] == BR_FIRST_PLAITS + 18u);
    }
    /* A track that sounds a note keeps its engine however long the modulation asks for another, and takes it
     * in the block its next note starts in. */
    br_env[0].stage = BR_ENV_SUSTAIN;
    for (unsigned frame = 0; frame < 5u; ++frame) {
        br_effective_sound[0].preset = BR_FIRST_PLAITS + 20u;
        br_effective_valid[0] = 1u;
        br_model_mono_limit();
        assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + 18u && !br_effective_valid[0]);
        assert(br_model_next[0] == BR_FIRST_PLAITS + 20u);
    }
    br_effective_sound[0].preset = BR_FIRST_PLAITS + 20u;
    br_model_note[0] = 1u;
    br_model_mono_limit();
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + 20u);
    br_model_note[0] = 0u;                                  /* the next block's top (br_engine_render) */
    /* Two tracks start notes in one block with a moved engine: one changes, the other keeps its engine for
     * this note (its note mark is used up) and changes at its next. */
    br_env[0].stage = br_env[1].stage = BR_ENV_SUSTAIN;
    br_effective_sound[0].preset = br_effective_sound[1].preset = BR_FIRST_PLAITS + 5u;
    br_model_note[0] = br_model_note[1] = 1u;
    br_model_mono_limit();
    assert((br_effective_sound[0].preset == BR_FIRST_PLAITS + 5u) + (br_effective_sound[1].preset == BR_FIRST_PLAITS + 5u) == 1u);
    {
        unsigned late = br_effective_sound[0].preset == BR_FIRST_PLAITS + 5u ? 1u : 0u;
        br_model_note[0] = br_model_note[1] = 0u;           /* the next block: no note starts */
        br_effective_sound[late].preset = BR_FIRST_PLAITS + 5u;
        br_model_mono_limit();
        assert(br_effective_sound[late].preset != BR_FIRST_PLAITS + 5u);       /* still its old note */
        br_effective_sound[late].preset = BR_FIRST_PLAITS + 5u;
        br_model_note[late] = 1u;
        br_model_mono_limit();
        assert(br_effective_sound[late].preset == BR_FIRST_PLAITS + 5u);
    }
    /* A sound replaced by hand is taken at once, under a sounding note too. */
    br_cached_sound[0].preset = BR_FIRST_PLAITS + 9u;
    br_effective_sound[0].preset = BR_FIRST_PLAITS + 9u;
    br_model_mono_limit();
    assert(br_effective_sound[0].preset == BR_FIRST_PLAITS + 9u && br_model_mono_applied[0] == BR_FIRST_PLAITS + 9u);
    puts("experimental model target: depth, range, kit exclusion, session and the engine per note passed");
    return 0;
}
