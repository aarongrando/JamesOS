/* Punch-in FX through the real app: keys, page switch, persistence, trem. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include "host_intro.h"
#include <assert.h>
#include <math.h>

static void setup(void)
{
    br_app_init(); host_after_intro(); fm1_ms = 1000u;
    br_ui.page = BR_PAGE_HOME; br_ui.part = 0u;
    br_load_preset(0u, BR_FIRST_PLAITS);
}

static double rms_block(void)
{
    int32_t audio[BR_BLOCK * 2u] = {0};
    double sum = 0.0;
    assert(app_audio(audio, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
    for (uint32_t i = 0u; i < BR_BLOCK * 2u; ++i) sum += (double)audio[i] * audio[i];
    return sqrt(sum / (BR_BLOCK * 2u));
}

int main(void)
{
    /* Keys and pages. */
    setup();
    br_key_down(25u, 1);
    assert(br_ui.page == BR_PAGE_PUNCH && br_punch_effect == BR_PUNCH_NONE && !br_ui.held_note[25]);
    br_key_down(8u, 1);  assert(br_punch_effect == BR_PUNCH_ECHO && !br_ui.held_note[8]);
    br_key_up(8u);       assert(br_punch_effect == BR_PUNCH_NONE);
    br_key_down(13u, 1); br_key_down(15u, 1); br_key_up(13u);
    assert(br_punch_effect == BR_PUNCH_FILTER);
    br_key_down(20u, 1); assert(br_punch_effect == BR_PUNCH_FILTER);   /* other group ignored */
    br_key_up(20u); br_key_up(15u);
    assert(br_punch_effect == BR_PUNCH_NONE);
    br_key_down(1u, 1);
    br_key_up(25u);
    assert(br_ui.page == BR_PAGE_HOME && br_punch_effect == BR_PUNCH_NONE);
    br_key_up(1u); assert(!br_ui.held_note[1]);                         /* no stray note-off state */
    /* Each key picks one mode of its effect: loop_len / echo_time / filter_shape / trem_rate numbering. */
    {
        static const uint8_t key[9] = {1, 3, 5, 8, 10, 13, 15, 17, 20};
        static const uint8_t effect[9] = {1, 1, 1, 2, 2, 3, 3, 3, 4};
        static const uint8_t mode[9] = {1, 2, 3, 1, 2, 0, 1, 2, 1};
        setup(); br_key_down(25u, 1);
        for (uint32_t i = 0u; i < 10u; ++i) {
            uint32_t k = i == 9u ? 22u : key[i], e = i == 9u ? 4u : effect[i], m = i == 9u ? 2u : mode[i];
            br_key_down(k, 1);
            assert(br_punch_effect == e && br_punch_mode == m);
            if (e == BR_PUNCH_LOOP) assert(br_punch_loop_len == m);
            br_key_up(k);
            assert(br_punch_effect == BR_PUNCH_NONE);
        }
        /* Sliding changes only the mode; the newest held key rules; a release falls back to the earlier one. */
        br_key_down(13u, 1); assert(br_punch_effect == BR_PUNCH_FILTER && br_punch_mode == 0u);
        br_key_down(17u, 1); assert(br_punch_effect == BR_PUNCH_FILTER && br_punch_mode == 2u);
        br_key_down(15u, 1); assert(br_punch_mode == 1u);
        br_key_up(15u); assert(br_punch_effect == BR_PUNCH_FILTER && br_punch_mode == 2u);
        br_key_up(17u); assert(br_punch_effect == BR_PUNCH_FILTER && br_punch_mode == 0u);
        br_key_down(8u, 1); assert(br_punch_effect == BR_PUNCH_FILTER && br_punch_mode == 0u);   /* other group ignored */
        br_key_up(8u);
        br_key_up(13u); assert(br_punch_effect == BR_PUNCH_NONE);
        br_key_up(25u);
    }
    /* Outside the mode a black key still plays its note. */
    br_key_down(8u, 1);
    assert(br_ui.held_note[8] && br_punch_effect == BR_PUNCH_NONE);
    br_key_up(8u);
    /* On other pages the shift key is an ordinary key with its old role. */
    setup(); br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u;
    br_key_down(25u, 1);
    assert(br_ui.page == BR_PAGE_SEQ && !br_punch_ks.shift);
    br_key_up(25u);

    /* Playback hint, held-mode contrast, and a left-to-right active-group chase. */
    setup(); br_playing=1u; br_leds();
    assert(host_led_level_state[KEY_LED(25)]==FM1_LED_MID);
    assert(host_led_level_state[KEY_LED(1)]==FM1_LED_DIM);
    br_playing=0u; br_leds(); assert(host_led_level_state[KEY_LED(25)]==FM1_LED_DIM);
    br_key_down(25u,1); br_leds();
    for(uint32_t k=0;k<27u;++k)
        assert(host_led_level_state[KEY_LED(k)]==(br_black_key(k)?FM1_LED_BRIGHT:FM1_LED_DIM));
    br_key_down(1u,1); br_leds();
    assert(host_led_level_state[KEY_LED(1)]==FM1_LED_BRIGHT);
    assert(host_led_level_state[KEY_LED(3)]==FM1_LED_MID);
    assert(host_led_level_state[KEY_LED(5)]==FM1_LED_DIM);
    /* The key of the live mode (here the only one held) stays the brightest; the chase of the rest tops out at MID. */
    fm1_ms+=100u; br_leds();
    assert(host_led_level_state[KEY_LED(1)]==FM1_LED_BRIGHT);
    assert(host_led_level_state[KEY_LED(3)]==FM1_LED_MID);
    assert(host_led_level_state[KEY_LED(5)]==FM1_LED_MID);
    br_key_down(5u,1); br_leds();                          /* slide: the newest key is the live mode */
    for(uint32_t t=0u;t<3u;++t) {
        assert(host_led_level_state[KEY_LED(5)]==FM1_LED_BRIGHT);
        assert(host_led_level_state[KEY_LED(1)]!=FM1_LED_BRIGHT && host_led_level_state[KEY_LED(3)]!=FM1_LED_BRIGHT);
        fm1_ms+=100u; br_leds();
    }
    br_key_up(5u); br_leds(); assert(host_led_level_state[KEY_LED(1)]==FM1_LED_BRIGHT);   /* falls back to key 1 */
    assert(host_led_level_state[KEY_LED(5)]!=FM1_LED_BRIGHT);
    br_key_down(8u,1); br_leds(); assert(host_led_level_state[KEY_LED(8)]==FM1_LED_BRIGHT);
    br_key_up(8u); br_key_up(1u); br_leds();
    assert(host_led_level_state[KEY_LED(1)]==FM1_LED_BRIGHT);
    br_key_down(8u,1); br_leds();
    assert(host_led_level_state[KEY_LED(8)]==FM1_LED_BRIGHT && host_led_level_state[KEY_LED(10)]==FM1_LED_MID);
    fm1_ms+=100u; br_leds();
    assert(host_led_level_state[KEY_LED(8)]==FM1_LED_BRIGHT && host_led_level_state[KEY_LED(10)]==FM1_LED_MID);
    br_leds_mode(1u);
    for(uint32_t k=0;k<27u;++k) assert(host_led_level_state[KEY_LED(k)]==FM1_LED_OFF);
    br_key_up(8u); br_key_up(25u); br_leds();
    assert(host_led_level_state[KEY_LED(25)]==FM1_LED_DIM && host_led_level_state[KEY_LED(0)]==FM1_LED_BRIGHT);

    /* Every mode name fits its 2x badge (240 px canvas, 10 px of padding per side-scale) and the 40-char message. */
    for (uint32_t e = BR_PUNCH_LOOP; e <= BR_PUNCH_TREM; ++e)
        for (uint32_t m = 0u; m < 4u; ++m) {
            const char *n = br_punch_mode_name(e, m);
            assert(*n && br_widget_text_width_scaled(n, 2) + 20 <= 240 && strlen(n) + 6u < sizeof br_ui.message);
        }
    /* Active effect owns the parameter highlight; LOOP has no knob, so nothing is lit for it. */
    setup(); br_key_down(25u,1); br_draw();
    for(uint32_t group=BR_PUNCH_LOOP;group<=BR_PUNCH_TREM;++group) {
        static const uint8_t keys[5]={0,1,8,13,20};
        static uint16_t badge[240*20];
        br_key_down(keys[group],1); br_draw();
        assert(br_active_knob()==(group==BR_PUNCH_LOOP?4u:group-1u));
        assert(br_ui.screen[BR_PAGE_PUNCH]==0u && br_screen_count()==1u);
        memcpy(badge,fb+46u*240u,sizeof badge);
        br_key_up(keys[group]); br_draw();
        assert(br_active_knob()==4u);
        assert(memcmp(badge,fb+46u*240u,sizeof badge));
    }
    br_key_up(25u);

#if BR_PRODUCT_SMK37
    /* SMK-37 Pro: REPEAT is the punch shift and the pads pick the effect. smk37_panel.c (device-only
     * panel scanning) feeds REPEAT to br_punch_key(BR_PUNCH_SHIFT_KEY) + br_punch_changed() and sets
     * br_punch_ks.active / br_punch_effect from the pad group (smk37_punch_pads.h, unit-tested by
     * run_smk37_units.py). The keyboard punch keys above are the host's stand-in for the pads; here
     * the pad path is applied as the panel does. */
    setup(); br_ui.page = BR_PAGE_HOME;
    assert(br_punch_key(&br_punch_ks, BR_PUNCH_SHIFT_KEY, 1u)); br_punch_changed();
    assert(br_ui.page == BR_PAGE_PUNCH && br_punch_page());
    assert(br_page_plays_keys());                 /* the keybed keeps playing on the SMK PUNCH page */
    for(uint32_t group=BR_PUNCH_LOOP;group<=BR_PUNCH_TREM;++group) {
        static uint16_t badge[240*20];
        br_punch_ks.active=(uint8_t)group; br_punch_effect=group; br_ui.redraw=1u; br_draw();
        assert(br_ui.screen[BR_PAGE_PUNCH]==0u);
        assert(br_active_knob()==(group==BR_PUNCH_LOOP?4u:group-1u));
        memcpy(badge,fb+46u*240u,sizeof badge);
        br_punch_ks.active=BR_PUNCH_NONE; br_punch_effect=BR_PUNCH_NONE; br_ui.redraw=1u; br_draw();
        assert(br_active_knob()==4u);
        assert(memcmp(badge,fb+46u*240u,sizeof badge));   /* the running effect shows on the page */
    }
    assert(br_punch_key(&br_punch_ks, BR_PUNCH_SHIFT_KEY, 0u)); br_punch_changed();
    assert(br_ui.page == BR_PAGE_HOME && br_punch_effect == BR_PUNCH_NONE);
#endif

    /* The settings page is one screen: knob 1 blank, FEEDBACK, AMOUNT, DEPTH. Mode settings are not edited here. */
    setup(); br_key_down(25u, 1);
    assert(br_screen_count() == 1u);
    assert(br_control(0u).label[0] == '\0');
    assert(!strcmp(br_control(1u).label, "FEEDBACK") && !strcmp(br_control(2u).label, "AMOUNT") &&
           !strcmp(br_control(3u).label, "DEPTH"));
    br_control_turn(1u, 5); br_control_turn(2u, -4); br_control_turn(3u, 9);
    assert(br_punch_cfg.echo_fb == 17u && br_punch_cfg.filter_amount == 16u && br_punch_cfg.trem_depth == 31u);
    {   br_punch_cfg_t d = BR_PUNCH_CFG_DEFAULTS;
        assert(br_punch_cfg.loop_len == d.loop_len && br_punch_cfg.echo_time == d.echo_time &&
               br_punch_cfg.filter_shape == d.filter_shape && br_punch_cfg.trem_rate == d.trem_rate); }
    br_buttons(1u << BTN_OCT_UP);
    assert(br_ui.screen[BR_PAGE_PUNCH] == 0u);
    br_key_up(25u);

    /* LOOP: the live mode reaches the sequencer while held, and sliding to a shorter slice takes over at once. */
    setup(); br_part[0].length = 16u; br_part[0].division = 1u;
    br_playing = 1u; br_key_down(25u, 1); br_key_down(3u, 1);
    assert(br_punch_loop_len == 2u && br_punch_mode == 2u && br_punch_cfg.loop_len == 2u);
    br_loop_on[0] = 0u; br_step_pos[0] = 0u; br_seq_next[0] = 1u;
    br_seq_step(0u); assert(br_step_pos[0] == 1u);
    br_seq_step(0u); assert(br_step_pos[0] == 2u);
    /* The next index is 3 in the old four-step slice. */
    br_key_down(5u, 1);
    assert(br_punch_loop_len == 3u && br_punch_cfg.loop_len == 2u);    /* the settings are left alone */
    for (uint32_t i = 0u; i < 8u; ++i) {
        br_seq_step(0u);
        assert(br_step_pos[0] == (i + 1u) % 2u);
    }
    assert(br_active_knob() == 4u);
    assert(br_control(0u).label[0] == '\0');
    assert(!strcmp(br_oct_hint(), ""));
    br_key_up(5u); assert(br_punch_loop_len == 2u);                    /* back to the earlier key */
    br_key_up(3u);
    br_key_down(1u, 1);
    assert(br_ui.screen[BR_PAGE_PUNCH] == 0u && br_punch_loop_len == 1u);
    br_key_up(1u); br_key_up(25u);

    /* Session round trip, and a session from before punch-in loads with defaults. */
    {
        br_session_t saved; br_punch_cfg_t keep = br_punch_cfg;
        assert(br_capture(&saved) && br_session_valid(&saved));
        assert(saved.b[br_v17_wire_at(BR_V17_ROW(K, punch_trem_depth), 0u, 0u)] == keep.trem_depth);
        { static const br_punch_cfg_t d = BR_PUNCH_CFG_DEFAULTS; br_punch_cfg = d; }
        assert(br_restore(&saved) && !memcmp(&keep, &br_punch_cfg, sizeof keep));
        saved.b[br_v17_wire_at(BR_V17_ROW(K, punch_echo_feedback), 0u, 0u)] = 0x77u;   /* clamped to 31 */
        assert(br_session_valid(&saved) && br_restore(&saved) && br_punch_cfg.echo_fb == 31u);
        { static const br_punch_cfg_t d = BR_PUNCH_CFG_DEFAULTS; br_punch_cfg = d; }
        assert(br_capture(&saved) && saved.b[br_v17_wire_at(BR_V17_ROW(K, chord_style), 0u, 0u)] == 0u);   /* v22: the old punch-mode bytes are chord settings now */
    }

    /* Trem chops the output while held and stops when released. */
    setup(); br_punch_cfg.trem_rate = 0u; br_punch_cfg.trem_depth = 31u;   /* the settings' rate is not used */
    br_engine_note_on(0u, 60u, 100u);
    for (uint32_t i = 0u; i < 20u; ++i) (void)rms_block();
    double loud = 0.0, quiet = 1e18, level;
    for (uint32_t i = 0u; i < 20u; ++i) { level = rms_block(); if (level > loud) loud = level; }
    br_key_down(25u, 1); br_key_down(20u, 1);
    assert(br_punch_effect == BR_PUNCH_TREM);
    for (uint32_t i = 0u; i < 100u; ++i) { level = rms_block(); if (level < quiet) quiet = level; }
    assert(loud > 100.0 && quiet < 0.2 * loud);
    br_key_up(20u); br_key_up(25u);
    for (uint32_t i = 0u; i < 60u; ++i) level = rms_block();
    assert(level > 0.5 * loud);
    /* The DSP follows the live mode: key 22 (TREM 1/16) chops twice as fast as key 20 (1/8), whatever the settings say. */
    {
        uint32_t edges[2];
        for (uint32_t t = 0u; t < 2u; ++t) {
            uint32_t key = t ? 22u : 20u, was_low = 0u;
            edges[t] = 0u;
            setup(); br_punch_cfg.trem_rate = 0u; br_punch_cfg.trem_depth = 31u;
            br_engine_note_on(0u, 60u, 100u);
            for (uint32_t i = 0u; i < 40u; ++i) (void)rms_block();
            br_key_down(25u, 1); br_key_down(key, 1);
            assert(br_punch_mode == (t ? 2u : 1u));
            for (uint32_t i = 0u; i < 400u; ++i) {
                uint32_t low = rms_block() < 0.5 * loud;
                if (low != was_low) ++edges[t];
                was_low = low;
            }
            br_key_up(key); br_key_up(25u);
        }
        assert(edges[0] >= 12u && edges[1] * 10u >= edges[0] * 16u);
    }
    /* With the sequencer playing, the chop opens on the beat grid whenever the key goes down. */
    for (uint32_t t = 0u; t < 2u; ++t) {
        uint32_t period = br_engine_quarter_frames() / 2u, was_low = 0u, rises = 0u;   /* key 20: 1/8 */
        setup(); br_punch_cfg.trem_depth = 31u;
        br_engine_note_on(0u, 60u, 100u);
        br_engine_midi_transport(0xFAu);
        for (uint32_t i = 0u; i < (t ? 61u : 37u); ++i) (void)rms_block();
        br_key_down(25u, 1); br_key_down(20u, 1);
        for (uint32_t i = 0u; i < 400u; ++i) {
            uint32_t at = br_engine_metro_frames() % period, low = rms_block() < 0.5 * loud;
            if (was_low && !low) {                     /* opened in this block: within two blocks of the grid */
                assert(at < 2u * BR_BLOCK || at > period - 2u * BR_BLOCK);
                ++rises;
            }
            was_low = low;
        }
        assert(rises >= 6u);
        br_key_up(20u); br_key_up(25u);
        br_engine_midi_transport(0xFCu);
    }
    /* Loop: repeat a slice of the bar while held, then resume in sync. */
    setup();
    br_part[0].length = 16u; br_part[0].division = 1u;
    for (uint32_t i = 0u; i < 16u; ++i) br_part[0].step[i] = BR_NOTE_STEP(48u + i, 100u);
    br_engine_midi_transport(0xFAu);
    uint32_t seen[64], count = 0u, previous = 99u, steps_total = 0u, start_pos = 0u;
    (void)steps_total;
    for (uint32_t b = 0u; b < 200u; ++b) {            /* about 9 steps of normal playback */
        (void)rms_block();
        if (br_step_pos[0] != previous) { previous = br_step_pos[0]; ++steps_total; }
    }
    start_pos = previous;
    br_punch_loop_len = 3u;                              /* 1/8 bar: two steps */
    br_punch_effect = BR_PUNCH_LOOP;
    for (uint32_t b = 0u; b < 400u; ++b) {
        (void)rms_block();
        if (br_step_pos[0] != previous) { previous = br_step_pos[0]; ++steps_total; if (count < 64u) seen[count++] = previous; }
    }
    assert(count >= 12u);
    for (uint32_t i = 1u; i < count; ++i)                /* alternates between two neighbouring steps */
        assert(seen[i] == seen[i - 1u] ? 0 : (seen[i] == seen[0] || seen[i] == (seen[0] + 1u) % 16u || seen[i] == (seen[0] + 15u) % 16u));
    for (uint32_t i = 2u; i < count; ++i) assert(seen[i] == seen[i - 2u]);
    br_punch_effect = BR_PUNCH_NONE;
    {   /* run until the position changes: it must be where the song would be */
        uint32_t resumed = 99u, guard = 0u;
        while (guard++ < 100u) { (void)rms_block(); if (br_step_pos[0] != previous) { resumed = br_step_pos[0]; ++steps_total; break; } }
        assert(resumed != 99u);
        /* Each loop step stood for one step of the song, so the song is now at
         * the step after the one in flight at the punch, plus the steps looped. */
        assert(resumed == (start_pos + 1u + count) % 16u);
    }
    printf("punch-in key, page, settings, session, trem and loop checks passed%s\n",
           BR_PRODUCT_SMK37 ? " (SMK-37: plus REPEAT shift and pad effects)" : "");
    return 0;
}
