/* SMK-37 Chord mode through the real UI and the polyphonic engine: the CHORD button, the pads, keys that play
 * chords, HOLD and the pedal, the arpeggiator, MIDI out, the CHORD screen. Polyphony is entered and left by
 * dinghy.c's host model of the foreground transition (tests/poly_ui_host.h). The pads (device only) are driven
 * through br_smk_chord_pads(pressed, held), which smk37_panel.c calls with the pad scan. */
#define POLY_UI_HOST_TEST 1
#define MIDI_OUT_TEST_CAPTURE 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>
#include <sys/stat.h>

static int32_t blk[2u * HALF_FRAMES];
static void tick(void)
{
    br_chord_voice_room = 7u;                   /* the room the device foreground gives an idle unit */
    ++fm1_ms; br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
}
static void ticks(uint32_t n) { while (n--) tick(); }
/* (12 ticks: the balancer starts a chord's notes over the next blocks, one cold start a block) */
static void keys(uint32_t mask) { host_note_pressed |= mask & ~fm1_in.notes; fm1_in.notes = mask; ticks(12); }
static void tap(uint32_t button)
{
    fm1_in.buttons |= 1u << button; host_pressed |= 1u << button; tick();
    fm1_in.buttons &= ~(1u << button); host_released |= 1u << button; ticks(3);
}
static void long_press(uint32_t button)
{
    fm1_in.buttons |= 1u << button; host_pressed |= 1u << button; ticks(820);
    fm1_in.buttons &= ~(1u << button); host_released |= 1u << button; ticks(3);
}
#define K(k) (1u << (k))
#define PAD(p) (1u << (p))
/* Polyphony is the voice load balancer's (owner, 7 Dec 2026): a held note is the track's own voice or one
 * of the balancer's. These read both, over the three synth tracks. A voice index: 0..2 a track's own, 8 + v
 * the balancer's voice v. A voice waiting for its start block counts as sounding. */
static uint32_t held(void) { return (uint32_t)br_live_count[0] + br_live_count[1] + br_live_count[2]; }
static int chord_live(const br_chord_voice_t *c)
{ return c->part < BR_SYNTH_PARTS && !c->late_off && (c->pending || (c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE)); }
static int own_live(uint32_t p) { return br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE; }
static uint32_t sounding(void)
{
    uint32_t n = 0;
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) n += (uint32_t)own_live(p);
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v) n += (uint32_t)chord_live(&br_chord_voice[v]);
    return n;
}
static int voice_with_note(uint32_t note)
{
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) if (own_live(p) && br_env[p].note == note) return (int)p;
    for (uint32_t v = 0; v < BR_CHORD_VOICES; ++v)
        if (chord_live(&br_chord_voice[v]) && br_chord_voice[v].note == note) return (int)(8u + v);
    return -1;
}
/* 1: the selected track's held notes sound together; 0: one voice. (Once: whole-unit polyphony on or off.) */
static uint32_t wait_poly(uint32_t want, uint32_t limit)
{
    while (limit-- && (br_ui.part < BR_SYNTH_PARTS && br_poly_live_now(br_ui.part)) != want) tick();
    return (br_ui.part < BR_SYNTH_PARTS && br_poly_live_now(br_ui.part)) == want;
}
/* a pad press (and, with hold, it stays down) */
static void pad_down(uint32_t pad) { br_smk_chord_pads((uint16_t)PAD(pad), (uint16_t)(PAD(pad) | br_smk_chord_pads_down)); }
static void pad_up(uint32_t pad) { br_smk_chord_pads(0, (uint16_t)(br_smk_chord_pads_down & ~PAD(pad))); }
static void pad_tap(uint32_t pad) { pad_down(pad); pad_up(pad); }
static uint32_t stage_of(uint32_t note)     /* the envelope stage of the voice sounding this note (0 if none) */
{
    int v = voice_with_note(note);
    return v < 0 ? 0u : v < 8 ? br_env[v].stage : br_chord_voice[v - 8].pending ? 255u : br_chord_voice[v - 8].env.stage;
}
static void notes_are(const uint8_t *want, uint32_t n)   /* the arpeggiator's notes, any order */
{
    assert(br_arp_keys[0].count == n);
    for (uint32_t i = 0; i < n; ++i) { uint32_t f = 0; for (uint32_t j = 0; j < n; ++j) f |= br_arp_keys[0].notes[j] == want[i]; assert(f); }
}
static void chord_is_(int line, uint32_t a, uint32_t b, uint32_t c, uint32_t d)   /* the sounding notes (0: none) */
{
    uint32_t want[4] = {a, b, c, d}, n = 0;
    for (uint32_t i = 0; i < 4u; ++i) if (want[i]) { if (voice_with_note(want[i]) < 0) fprintf(stderr, "chord_is at line %d: note %u missing\n", line, want[i]); assert(voice_with_note(want[i]) >= 0); ++n; }
    if (sounding() != n) fprintf(stderr, "chord_is at line %d: %u sounding, want %u\n", line, sounding(), n);
    assert(sounding() == n);
}
#define chord_is(a, b, c, d) chord_is_(__LINE__, a, b, c, d)
static void clear(void)
{
    keys(0u); br_hold_on = 0u; br_smk_pedal_set(0); br_hold_release_all(); br_arp_on = 0u;
    smk_chord_panic(&br_smk_chord); br_smk_chord_pads_down = 0u; br_smk_chord_voicing = 0; br_smk_chord_key.enabled = 0u;
    br_smk_free_stop(0u); br_smk_last_valid = 0u; br_smk_chord_style = br_smk_chord_ext_add = br_smk_chord_secrets = 0u;
    br_midi_channels[0] = 0u;
    ticks(5);
}

/* A rectangle of the panel (fb) poisoned with 0xA5A5 that still holds a poisoned pixel everywhere was not drawn since. */
static int untouched_(unsigned x0, unsigned y0, unsigned w, unsigned h)
{
    for (unsigned y = y0; y < y0 + h; ++y) for (unsigned x = x0; x < x0 + w; ++x) if (fb[y * 240u + x] != 0xA5A5u) return 0;
    return 1;
}

int main(void)
{
    br_app_init(); fm1_ms = 2000;
    br_part[0].sound.voice_mode = 2u;
    tick();
    br_load_preset(0, BR_FIRST_PLAITS + 8u); ticks(3);
    assert(wait_poly(1u, 4000u) && br_ui.page == BR_PAGE_HOME && !br_smk_chord_on);

    /* The pure tables. */
    assert(smk_chord_pad_function(0) == SMK_CH_DIM && smk_chord_pad_function(3) == SMK_CH_SUS &&
           smk_chord_pad_function(8) == SMK_CH_E6 && smk_chord_pad_function(11) == SMK_CH_E9 &&
           smk_chord_pad_function(12) == SMK_CH_LOCK && smk_chord_pad_function(13) == SMK_PADFN_KEY &&
           smk_chord_pad_function(14) == SMK_PADFN_VOICE_DOWN && smk_chord_pad_function(15) == SMK_PADFN_VOICE_UP);
    for (uint32_t p = 4; p < 8u; ++p) assert(smk_chord_pad_function(p) == SMK_PADFN_NONE && !smk_chord_pad_dim(p, &br_smk_chord, 0u, 0u));
    assert(smk_pad_route(0u, 0u, 1u, SMK_PADS_DRUMS, 1u) == SMK_PADROUTE_CHORD && smk_pad_route(0u, 0u, 0u, SMK_PADS_PUNCH, 1u) == SMK_PADROUTE_CHORD);
    assert(smk_pad_route(1u, 0u, 1u, SMK_PADS_PUNCH, 1u) == SMK_PADROUTE_NONE && smk_pad_route(0u, 1u, 1u, SMK_PADS_PUNCH, 1u) == SMK_PADROUTE_NONE);
    assert(smk_pad_route(0u, 0u, 1u, SMK_PADS_DRUMS, 0u) == SMK_PADROUTE_DRUMS);
    {   /* The pattern page's pads: 11 pattern keys (black); on the BLOCK screen pads 1 to 7 are the first seven
         * white keys (the block's mutes) and the other nine do nothing. The lights follow the block's mutes. */
        static const uint8_t pattern_key[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
        uint8_t rgb[3];
        for (uint32_t pad = 0; pad < 16u; ++pad) {
            uint32_t k = smk_pattern_pad_key(pad, 0u), w = smk_pattern_pad_key(pad, 1u);
            assert(pad < 11u ? k == pattern_key[pad] && br_black_key(k) && br_key_place(k) == pad : k == SMK_PAD_NO_KEY);
            assert(pad < 7u ? !br_black_key(w) && br_key_place(w) == pad : w == SMK_PAD_NO_KEY);
        }
        smk_block_pad_rgb(1, 1u, 0x02u, rgb); assert(rgb[0] == 3u && rgb[1] == 8u && rgb[2] == 24u);     /* T2 muted: full */
        smk_block_pad_rgb(0, 1u, 0x02u, rgb); assert(rgb[0] == 0u && rgb[1] == 1u && rgb[2] == 4u);      /* T1 sounds: dim */
        smk_block_pad_rgb(6, 1u, 0x40u, rgb); assert(rgb[0] == 12u && rgb[1] == 4u && rgb[2] == 18u);    /* D4 muted */
        smk_block_pad_rgb(6, 0u, 0x40u, rgb); assert(!(rgb[0] | rgb[1] | rgb[2]));                       /* no block here */
        smk_block_pad_rgb(7, 1u, 0xFFu, rgb); assert(!(rgb[0] | rgb[1] | rgb[2]));                       /* pads 8 to 16 */
    }
    assert(smk_chord_voicing_step(12, 1) == 12 && smk_chord_voicing_step(-12, -1) == -12 && smk_chord_voicing_step(0, 1) == 1);
    {
        smk_chord_t s; memset(&s, 0, sizeof s);
        assert(smk_chord_pad_dim(2, &s, 0u, 0u) == 4u && smk_chord_pad_dim(2, &s, 0u, PAD(2)) == 1u && smk_chord_pad_dim(13, &s, 1u, 0u) == 1u);
        smk_chord_func(&s, SMK_CH_MAJ, 1u); smk_chord_func(&s, SMK_CH_E7, 1u);
        smk_chord_func(&s, SMK_CH_LOCK, 1u);
        smk_chord_func(&s, SMK_CH_MAJ, 0u); smk_chord_func(&s, SMK_CH_E7, 0u);
        assert(smk_chord_pad_dim(2, &s, 0u, 0u) == 1u && smk_chord_pad_dim(9, &s, 0u, 0u) == 1u && smk_chord_pad_dim(10, &s, 0u, 0u) == 4u &&
               smk_chord_pad_dim(12, &s, 0u, 0u) == 1u && smk_chord_pad_dim(14, &s, 0u, 0u) == 4u && smk_chord_pad_dim(14, &s, 0u, PAD(14)) == 1u);
    }

    /* 1. A tap on CHORD toggles Chord mode. */
    tap(BTN_EDIT);
    assert(br_smk_chord_on && !strcmp(br_ui.message, "CHORD ON") && host_led_state[BTN_EDIT]);
    tap(BTN_EDIT);
    assert(!br_smk_chord_on && !strcmp(br_ui.message, "CHORD OFF") && !host_led_state[BTN_EDIT]);
    /* A hold opens the CHORD screen and does not toggle; a hold on it returns. */
    br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 1u; tick();
    long_press(BTN_EDIT);
    assert(!br_smk_chord_on && br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 5u && !strcmp(br_header_title(), "CHORD"));
    long_press(BTN_EDIT);                           /* a second hold: CHORD PLAY (screen 6) */
    assert(!br_smk_chord_on && br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 6u && !strcmp(br_header_title(), "CHORD PLAY"));
    long_press(BTN_EDIT);                           /* a third: back to where the first came from */
    assert(!br_smk_chord_on && br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 1u && br_ui.screen[BR_PAGE_HOME] == 0u);
    printf("button: tap toggles, hold opens the screen ok\n");

    /* 2. Switching on turns polyphony on if it is off; off never changes it. */
    br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 0u;
    br_part[0].sound.voice_mode = 1u; assert(wait_poly(0u, 4000u));
    tap(BTN_EDIT);
    assert(br_smk_chord_on && br_part[0].sound.voice_mode == 2u && !strcmp(br_ui.message, "CHORD ON: POLYPHONY ON") && wait_poly(1u, 4000u));
    tap(BTN_EDIT);
    assert(!br_smk_chord_on && br_part[0].sound.voice_mode == 2u);
    tap(BTN_EDIT); assert(br_smk_chord_on && !strcmp(br_ui.message, "CHORD ON"));      /* already on: no change to say */
    assert(wait_poly(1u, 4000u));
    printf("polyphony follows Chord mode on ok\n");

    /* 3. A key plays the chord; a type pad, an extension, the newest type pad wins. */
    pad_down(2); keys(K(7));                        /* MAJ, note 60 */
    assert(held() == 3u); chord_is(60, 64, 67, 0);
    assert(br_ui.held_note[7] == 61u && (*br_chord_at(7u, 0u)).n == 3u);
    keys(0u); pad_up(2); assert(held() == 0u && sounding() == 0u);
    pad_down(2); pad_down(1); keys(K(7));           /* MAJ then MIN held: the newest, MIN */
    chord_is(60, 63, 67, 0);
    pad_down(2); chord_is(60, 63, 67, 0);           /* (pad changes while a key is held change nothing) */
    keys(0u); pad_up(2); pad_up(1);
    pad_down(1); pad_down(9); keys(K(7));           /* MIN + m7 (pad 9) */
    chord_is(60, 63, 67, 70);
    keys(0u); pad_up(1); pad_up(9);
    assert(sounding() == 0u);
    {   /* the shared chord table: twelve chords at once, a thirteenth key plays a single note, all let go */
        uint32_t used = 0u;
        pad_down(2); keys((1u << 13) - 1u);
        for (uint32_t i = 0u; i < BR_CHORD_SLOTS; ++i) used += br_chord_slot[i].v.n != 0u;
        assert(used == BR_CHORD_SLOTS && !(*br_chord_at(12u, 0u)).n && br_ui.held_note[12]);
        keys(0u); pad_up(2);
        for (uint32_t i = 0u; i < BR_CHORD_SLOTS; ++i) assert(!br_chord_slot[i].v.n);
        assert(held() == 0u);
        printf("chord table full: single note, all released ok\n");
    }
    keys(K(7));                                     /* no type, Key Mode off: one note, as a single key */
    assert(held() == 1u && voice_with_note(60) >= 0 && (*br_chord_at(7u, 0u)).n == 0u);
    keys(0u);
    printf("keys play the shape the pads hold when they go down ok\n");

    /* 4. Key Mode: scale chords with no pad; a held type overrides; the KEY pad toggles it. */
    pad_tap(13); assert(br_smk_chord_key.enabled && !strcmp(br_ui.message, "KEY C MAJOR"));
    keys(K(7)); chord_is(60, 64, 67, 0); keys(0u);   /* C: C major */
    keys(K(9)); chord_is(62, 65, 69, 0); keys(0u);   /* D: D minor */
    keys(K(8)); chord_is(60, 65, 67, 0); keys(0u);   /* C# (key 8): off the scale: sus on the scale note below (C) */
    pad_down(3); keys(K(7)); chord_is(60, 65, 67, 0); keys(0u); pad_up(3);          /* a held type overrides: sus */
    pad_tap(13); assert(!br_smk_chord_key.enabled && !strcmp(br_ui.message, "KEY OFF"));
    printf("Key Mode ok\n");

    /* 5. LOCK from the pads and from the screen. */
    pad_down(2); pad_tap(12); pad_up(2);             /* MAJ latched by LOCK (pressed while MAJ is held) */
    assert(br_smk_chord.lock && !strcmp(br_ui.message, "CHORD LOCK ON"));
    keys(K(7)); chord_is(60, 64, 67, 0); keys(0u);
    pad_tap(12); assert(!br_smk_chord.lock);
    keys(K(7)); assert(sounding() == 1u); keys(0u);
    br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u; tick();
    assert(!strcmp(br_control(3).label, "LOCK") && br_control(3).value == 0);
    br_control_turn(3, 1); assert(br_smk_chord.lock && br_control(3).value == 1);
    br_control_turn(3, -1); assert(!br_smk_chord.lock);
    br_ui.screen[BR_PAGE_HOME] = 0u; tick();
    printf("LOCK ok\n");

    /* 6. VOICING pads. */
    pad_tap(15); assert(br_smk_chord_voicing == 1 && !strcmp(br_ui.message, "VOICING +1"));
    pad_tap(14); pad_tap(14); assert(br_smk_chord_voicing == -1 && !strcmp(br_ui.message, "VOICING -1"));
    for (int i = 0; i < 20; ++i) pad_tap(15);
    assert(br_smk_chord_voicing == 12);
    for (int i = 0; i < 30; ++i) pad_tap(14);
    assert(br_smk_chord_voicing == -12);
    br_smk_chord_voicing = 0;
    for (uint32_t p = 4; p < 8u; ++p) { uint32_t before = br_smk_chord.held_type | br_smk_chord.held_ext << 4; pad_tap(p); assert(!br_smk_chord_pads_down && before == (uint32_t)(br_smk_chord.held_type | br_smk_chord.held_ext << 4)); }

    /* 7. The whole chord sustains under HOLD and the pedal and goes by the same rules as a note. */
    clear();
    pad_down(2); br_hold_on = 1u;
    keys(K(7)); keys(0u);
    assert(sounding() == 3u && (*br_chord_at(7u, 1u)).n == 3u && (*br_chord_at(7u, 0u)).n == 0u);
    keys(K(0)); chord_is(53, 57, 60, 0);             /* a new key with none held lets the old chord go */
    assert(voice_with_note(64) < 0 && voice_with_note(67) < 0);
    keys(0u); assert(sounding() == 3u);              /* ... and sustains the new one */
    br_hold_on = 0u; br_hold_release_all(); ticks(3);
    assert(sounding() == 0u && !(*br_chord_at(0u, 1u)).n);
    br_smk_pedal_set(1u);
    keys(K(7)); keys(0u); assert(sounding() == 3u);
    br_smk_pedal_set(0u); ticks(3); assert(sounding() == 0u);
    pad_up(2);
    printf("HOLD and the pedal keep and release the whole chord ok\n");

    /* 8. MIDI out sends the whole chord, on and off. */
    clear();
    br_midi_channels[0] = 1u; pad_down(2);
    { uint32_t n0 = host_midi_out_count;
      keys(K(7)); assert(host_midi_out_count == n0 + 3u);
      keys(0u); assert(host_midi_out_count == n0 + 6u && host_midi_out_last_status == 0x80u); }
    br_midi_channels[0] = 0u;
    { uint32_t n0 = host_midi_out_count; keys(K(7)); keys(0u); assert(host_midi_out_count == n0); }
    pad_up(2);

    /* 9. ARP takes every chord note; the release removes them all. */
    clear();
    br_arp_on = 1u; pad_down(2);
    keys(K(7));
    assert(br_arp_keys[0].count == 3u && br_ui.held_arp[7] && (*br_chord_at(7u, 0u)).n == 3u);
    assert(br_arp_keys[0].notes[0] == 60 && br_arp_keys[0].notes[1] == 64 && br_arp_keys[0].notes[2] == 67);
    keys(0u); assert(br_arp_keys[0].count == 0u && !(*br_chord_at(7u, 0u)).n);
    br_arp_on = 0u; pad_up(2);
    printf("ARP ok\n");

    /* 10. Chords record nothing. */
    clear();
    br_recording = 1u; pad_down(2);
    keys(K(7)); assert(br_record_key_generation[7] == 0u); keys(0u);
    br_recording = 0u; pad_up(2);

    /* 11. No polyphony: the synth plays the root only; MIDI still gets the chord. */
    clear();
    br_part[0].sound.voice_mode = 1u; assert(wait_poly(0u, 4000u));
    br_midi_channels[0] = 1u; pad_down(2);
    { uint32_t n0 = host_midi_out_count;
      keys(K(7));
      assert((*br_chord_at(7u, 0u)).n == 3u && (*br_chord_at(7u, 0u)).flags == (BR_CHORD_SYNTH_ROOT | BR_CHORD_MIDI) && host_midi_out_count == n0 + 3u);
      keys(0u); assert(host_midi_out_count == n0 + 6u); }
    br_midi_channels[0] = 0u; pad_up(2);
    br_part[0].sound.voice_mode = 2u; assert(wait_poly(1u, 4000u));

    /* 11b. The sequencer plays (owner, 5 Dec 2026): a POLY track still sounds the whole chord, each note on a
     * voice of its own; the key's release ends them all. */
    clear();
    tap(BTN_PLAY); ticks(20); assert(br_playing);
    br_chord_voice_room = 7u;                            /* the room the device foreground would give */
    pad_down(2);
    keys(K(7)); ticks(12);
    assert((*br_chord_at(7u, 0u)).n == 3u && ((*br_chord_at(7u, 0u)).flags & BR_CHORD_SYNTH_ALL));
    { uint32_t extra = 0u;
      for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) extra += br_chord_voice[v].part == 0u;
      if (br_live_count[0] != 3u || extra != 2u) fprintf(stderr, "live %u extra %u ready %u room %u\n", br_live_count[0], extra, br_poly_live_ready(0u), br_chord_voice_room);
      assert(br_live_count[0] == 3u && extra == 2u); }
    keys(0u); ticks(12); assert(br_live_count[0] == 0u);
    pad_up(2);
    tap(BTN_PLAY); ticks(20); assert(!br_playing && wait_poly(1u, 8000u));
    printf("the whole chord while the sequencer plays ok\n");

    /* 12. Track change and Chord mode off let every chord go. */
    clear();
    pad_down(2); keys(K(7)); assert(sounding() == 3u);
    br_smk_track_turn(1); ticks(3);
    assert(sounding() == 0u && !(*br_chord_at(7u, 0u)).n && !br_ui.held_note[7]);
    br_smk_track_turn(-1); keys(0u); ticks(3); assert(wait_poly(1u, 4000u));
    keys(K(7)); assert(sounding() == 3u);
    tap(BTN_EDIT);
    assert(!br_smk_chord_on && sounding() == 0u && !br_smk_chord.held_type && !(*br_chord_at(7u, 0u)).n);
    keys(0u); br_smk_chord_pads_down = 0u; pad_up(2);
    tap(BTN_EDIT); assert(br_smk_chord_on);
    printf("track change and Chord mode off release ok\n");

    /* 13. The drum track is unaffected. */
    clear();
    br_smk_track_turn(3); ticks(3);
    assert(br_ui.part == BR_DRUM_PART && !br_smk_chord_active());
    assert(smk_pad_route(0u, 0u, 1u, SMK_PADS_DRUMS, br_smk_chord_active()) == SMK_PADROUTE_DRUMS);
    pad_down(2); keys(K(7)); assert(!(*br_chord_at(7u, 0u)).n); keys(0u); pad_up(2);
    br_smk_track_turn(-3); ticks(3); assert(br_ui.part == 0u && br_smk_chord_active());

    /* 14. The CHORD screen: knobs, text, name, KNOB BANK. */
    br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u; br_ui.message[0] = 0; tick();
    assert(br_screen_count() == 7u && !strcmp(br_control(0).label, "VOICING") && !strcmp(br_control(1).label, "KEY") &&
           !strcmp(br_control(2).label, "SCALE") && !strcmp(br_control(3).label, "LOCK"));
    { char text[24];
      br_control_t c = br_control(0); br_control_text(0, &c, text); assert(!strcmp(text, "0"));
      host_encoder[ENC_KNOB1] += 3; tick(); assert(br_smk_chord_voicing == 3);
      c = br_control(0); br_control_text(0, &c, text); assert(!strcmp(text, "+3"));
      host_encoder[ENC_KNOB1] -= 6; tick(); c = br_control(0); br_control_text(0, &c, text); assert(br_smk_chord_voicing == -3 && !strcmp(text, "-3"));
      host_encoder[ENC_KNOB1] += 40; tick(); assert(br_smk_chord_voicing == 12);
      host_encoder[ENC_KNOB1] -= 40; tick(); assert(br_smk_chord_voicing == -12);
      br_smk_chord_voicing = 0;
      assert(br_control(1).value == 0 && !strcmp(br_control(1).text, "OFF"));
      host_encoder[ENC_KNOB2] += 2; tick();
      assert(br_smk_chord_key.enabled && br_smk_chord_key.tonic == 1u && !strcmp(br_control(1).text, "C#"));
      host_encoder[ENC_KNOB2] -= 2; tick(); assert(!br_smk_chord_key.enabled);
      host_encoder[ENC_KNOB3] += 1; tick(); assert(br_smk_chord_key.scale == 1u && !strcmp(br_control(2).text, "MINOR"));
      host_encoder[ENC_KNOB3] -= 1; tick(); assert(br_smk_chord_key.scale == 0u);
      br_ui.part = 0u;
      br_smk_chord_last.valid = 0u;
      char name[8], ext[16], notes[40];
      br_smk_chord_display(name, ext, notes); assert(!strcmp(name, "C") && !strcmp(notes, "C"));       /* nothing played: C, no type */
      pad_down(2); pad_down(9); keys(K(7)); keys(0u); pad_up(2); pad_up(9);
      br_smk_chord_display(name, ext, notes);
      assert(!strcmp(name, "C") && !strcmp(ext, "7") && !strcmp(notes, "C E G A#"));
      br_smk_chord_on = 0u; br_smk_chord_display(name, ext, notes); assert(!strcmp(name, "CHORD") && !ext[0]);
      br_smk_chord_on = 1u; }
    for (unsigned n = 0; (br_draw_more || br_ui.redraw) && n < 400u; ++n) br_app_tick();     /* it draws */
    { static uint16_t a[240u * 240u]; memcpy(a, fb, sizeof a);
      pad_down(1); keys(K(9)); keys(0u); pad_up(1);                                           /* another chord: another picture */
      for (unsigned n = 0; (br_draw_more || br_ui.redraw) && n < 400u; ++n) br_app_tick();
      assert(memcmp(a, fb, sizeof a)); }
    tap(BTN_HOME); assert(br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 0u);       /* KNOB BANK: HOME */
    { const uint8_t *ring = 0; br_ui.screen[BR_PAGE_HOME] = 5u; (void)br_nav_ring(&ring);
      for (uint32_t i = 0; i < 3u; ++i) assert(ring[i] != BR_NAV(BR_PAGE_HOME, 5)); br_ui.screen[BR_PAGE_HOME] = 0u; }
    /* the K1..K4 home knobs work there too, and the badge shows on another page */
    br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 0u; br_ui.redraw = 1u;
    for (unsigned n = 0; (br_draw_more || br_ui.redraw) && n < 400u; ++n) br_app_tick();
    printf("CHORD screen ok\n");

    /* 15. Play styles. SIMPLE: pad changes while keys are held change nothing (and a single note stays single). */
    clear(); br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 0u; tick();
    pad_down(2); keys(K(7)); pad_down(1); chord_is(60, 64, 67, 0); keys(0u); pad_up(2); pad_up(1);
    keys(K(7)); pad_down(2); assert(sounding() == 1u && !(*br_chord_at(7u, 0u)).n); keys(0u); pad_up(2);

    /* ADVANCED: a type press re-chords the held key (old notes off, new on); MIDI and the arpeggiator follow. */
    clear(); br_smk_chord_style = SMK_STYLE_ADVANCED; br_midi_channels[0] = 1u;
    pad_down(2); keys(K(7)); chord_is(60, 64, 67, 0); ticks(600);
    assert((*br_chord_at(7u, 0u)).type == SMK_CHORD_MAJ && (*br_chord_at(7u, 0u)).vel > 0u);
    { uint32_t n0 = host_midi_out_count, settled = stage_of(60);
      assert(settled == BR_ENV_SUSTAIN);
      pad_down(1); ticks(3);                        /* MAJ held, MIN pressed: the newest type */
      chord_is(60, 63, 67, 0); assert(voice_with_note(64) < 0 && stage_of(60) != settled);   /* struck again */
      assert((*br_chord_at(7u, 0u)).type == SMK_CHORD_MIN && br_smk_chord_last.type == SMK_CHORD_MIN && br_smk_chord_last.n == 3u);
      assert(host_midi_out_count == n0 + 6u && host_midi_out_last_status == 0x90u);     /* 3 off, 3 on */
      pad_up(1); pad_up(2); ticks(3); chord_is(60, 63, 67, 0);                           /* releasing pads changes nothing */
      assert(host_midi_out_count == n0 + 6u);
      keys(0u); assert(sounding() == 0u && host_midi_out_count == n0 + 9u); }
    br_midi_channels[0] = 0u;
    /* the key's extensions are kept across a type change; every held key follows */
    pad_down(2); pad_down(9); keys(K(7) | K(9)); assert((*br_chord_at(7u, 0u)).n == 4u && (*br_chord_at(9u, 0u)).n == 4u);
    pad_down(1); ticks(3);
    assert((*br_chord_at(7u, 0u)).type == SMK_CHORD_MIN && (*br_chord_at(9u, 0u)).type == SMK_CHORD_MIN &&
           (*br_chord_at(7u, 0u)).ext == SMK_EXT_7 && (*br_chord_at(9u, 0u)).ext == SMK_EXT_7);
    pad_up(1); pad_up(9); pad_up(2); keys(0u); ticks(5);
    pad_down(2); keys(K(7)); pad_tap(9); ticks(3); chord_is(60, 64, 67, 70);
    pad_down(1); ticks(3); chord_is(60, 63, 67, 70);                               /* the extension stays through a type change */
    pad_up(1); pad_up(2); keys(0u); ticks(5);
    /* arpeggiator */
    br_arp_on = 1u; pad_down(2); keys(K(7));
    notes_are((const uint8_t[]){60, 64, 67}, 3u);
    pad_down(1); notes_are((const uint8_t[]){60, 63, 67}, 3u); assert((*br_chord_at(7u, 0u)).flags == BR_CHORD_ARP);
    pad_down(9); notes_are((const uint8_t[]){60, 63, 67, 70}, 4u);                 /* ADD NOTE: the arpeggiator gains one */
    pad_up(9); pad_up(1); pad_up(2); pad_down(9); notes_are((const uint8_t[]){60, 63, 67}, 3u);   /* toggled off again */
    pad_up(9); keys(0u); assert(br_arp_keys[0].count == 0u && !(*br_chord_at(7u, 0u)).n);
    /* a latched arpeggiator: a re-chord of a held key replaces its notes, it does not stack old and new */
    br_hold_on = 1u; pad_down(2); keys(K(7));                                       /* HOLD latches the arpeggiator */
    notes_are((const uint8_t[]){60, 64, 67}, 3u);
    pad_down(1); notes_are((const uint8_t[]){60, 63, 67}, 3u);
    pad_up(1); pad_up(2); keys(0u); notes_are((const uint8_t[]){60, 63, 67}, 3u);   /* latched after the key */
    br_hold_on = 0u; br_hold_release_all(); br_arp_release_unheld(0u); assert(br_arp_keys[0].count == 0u);
    br_arp_on = 0u; ticks(5);

    /* A single note becomes a chord on a type press (not on an extension press). */
    clear(); br_smk_chord_style = SMK_STYLE_ADVANCED; br_midi_channels[0] = 1u;
    keys(K(7)); assert(sounding() == 1u && !(*br_chord_at(7u, 0u)).n);
    { uint32_t n0 = host_midi_out_count;
      pad_down(9); assert(sounding() == 1u && !(*br_chord_at(7u, 0u)).n && host_midi_out_count == n0);   /* ext: nothing */
      pad_down(2); ticks(3);
      chord_is(60, 64, 67, 70); assert((*br_chord_at(7u, 0u)).n == 4u && br_ui.held_note[7] == 61u);
      assert(host_midi_out_count == n0 + 1u + 4u);                               /* the note off, then the chord on */
      keys(0u); assert(sounding() == 0u && !(*br_chord_at(7u, 0u)).n); }
    pad_up(9); pad_up(2); br_midi_channels[0] = 0u; ticks(5);
    /* ... on the arpeggiator too */
    br_arp_on = 1u; keys(K(7)); notes_are((const uint8_t[]){60}, 1u);
    pad_down(2); notes_are((const uint8_t[]){60, 64, 67}, 3u);
    br_midi_channels[0] = 1u;
    br_midi(0x90, 64u, 100u); br_midi(0x80, 64u, 0u);
    notes_are((const uint8_t[]){60, 64, 67}, 3u); /* chord still supplies its third */
    br_midi(0x90, 67u, 100u); keys(0u);
    notes_are((const uint8_t[]){67}, 1u);         /* the MIDI key still supplies the fifth */
    br_midi(0x80, 67u, 0u); assert(br_arp_keys[0].count == 0u); br_midi_channels[0] = 0u;
    pad_up(2); br_arp_on = 0u;

    /* ADD NOTE: only the changed notes start or stop; PLAY CHORD strikes the whole chord again. */
    clear(); br_smk_chord_style = SMK_STYLE_ADVANCED; br_midi_channels[0] = 1u;
    pad_down(2); keys(K(7)); ticks(800);
    { int v60 = voice_with_note(60), v64 = voice_with_note(64), v67 = voice_with_note(67);
      uint32_t s60 = stage_of(60), n0 = host_midi_out_count;
      assert(s60 == BR_ENV_SUSTAIN && s60 == stage_of(64) && s60 == stage_of(67));
      pad_down(9); ticks(3);
      assert(voice_with_note(60) == v60 && voice_with_note(64) == v64 && voice_with_note(67) == v67);    /* the same voices ... */
      assert(stage_of(60) == s60 && stage_of(64) == s60 && stage_of(67) == s60);                        /* ... not struck again */
      assert(stage_of(70) != s60 && sounding() == 4u);
      assert(host_midi_out_count == n0 + 1u && host_midi_out_last_status == 0x90u && host_midi_out_last_note == 70u);
      assert((*br_chord_at(7u, 0u)).ext == SMK_EXT_7 && br_smk_chord_last.ext == SMK_EXT_7);
      pad_up(9); ticks(3); assert(sounding() == 4u && host_midi_out_count == n0 + 1u);
      pad_down(9); ticks(3);                                                    /* pressed again: toggles off */
      assert(voice_with_note(70) < 0 && sounding() == 3u && voice_with_note(60) == v60 && stage_of(60) == s60);
      assert(host_midi_out_count == n0 + 2u && host_midi_out_last_status == 0x80u && host_midi_out_last_note == 70u);
      pad_up(9);
      br_smk_chord_ext_add = 1u; ticks(800); n0 = host_midi_out_count;           /* PLAY CHORD */
      assert(stage_of(60) == s60);
      pad_down(9); ticks(3);
      chord_is(60, 64, 67, 70);
      assert(stage_of(60) != s60 && stage_of(64) != s60 && stage_of(67) != s60 && stage_of(70) != s60);
      assert(host_midi_out_count == n0 + 3u + 4u);
      pad_up(9); pad_up(2); keys(0u); }
    br_midi_channels[0] = 0u;

    /* LOCK on: every held key takes the latched chord on a pad edge; off on release goes back to a single note. */
    clear(); br_smk_chord_style = SMK_STYLE_ADVANCED;
    pad_tap(12); assert(br_smk_chord.lock);
    keys(K(7) | K(9)); assert(sounding() == 2u && !(*br_chord_at(7u, 0u)).n);
    pad_down(2); ticks(3);
    assert(sounding() == 6u && (*br_chord_at(9u, 0u)).n == 3u && voice_with_note(60) >= 0 && voice_with_note(64) >= 0 &&
           voice_with_note(67) >= 0 && voice_with_note(62) >= 0 && voice_with_note(66) >= 0 && voice_with_note(69) >= 0);
    pad_up(2); ticks(3); assert(sounding() == 6u);
    pad_tap(9); ticks(3); assert((*br_chord_at(7u, 0u)).ext == SMK_EXT_7 && (*br_chord_at(9u, 0u)).ext == SMK_EXT_7);   /* E7 latched: both keys got it */
    pad_tap(9); ticks(3); assert(!(*br_chord_at(7u, 0u)).ext && !(*br_chord_at(9u, 0u)).ext && (*br_chord_at(7u, 0u)).n == 3u && (*br_chord_at(9u, 0u)).n == 3u);
    pad_down(2); assert((*br_chord_at(7u, 0u)).n == 3u); ticks(3);          /* the same type again: off only on release */
    pad_up(2); ticks(3);
    assert(sounding() == 2u && !(*br_chord_at(7u, 0u)).n && !(*br_chord_at(9u, 0u)).n &&
           voice_with_note(60) >= 0 && voice_with_note(62) >= 0 && br_ui.held_note[7] == 61u);
    pad_tap(1); ticks(3); assert(sounding() == 6u);           /* MIN: both chords again */
    keys(0u); assert(sounding() == 0u && !(*br_chord_at(7u, 0u)).n);
    pad_tap(12); assert(!br_smk_chord.lock);

    /* FREE: with type or extension pads held and no key down a type press replays the last root. */
    clear(); br_smk_chord_style = SMK_STYLE_FREE;
    pad_down(2); assert(sounding() == 0u && !br_smk_free.n);             /* no root played yet: nothing */
    pad_up(2);
    keys(K(7)); keys(0u); assert(br_smk_last_valid && br_smk_last_note == 60u);
    pad_down(2); ticks(3); chord_is(60, 64, 67, 0); assert(br_smk_free.n == 3u && br_smk_chord_last.n == 3u);
    pad_down(1); ticks(3); chord_is(60, 63, 67, 0);                       /* further pads change it as in ADVANCED */
    pad_down(9); ticks(3); chord_is(60, 63, 67, 70);
    pad_up(2); pad_up(1); ticks(3); chord_is(60, 63, 67, 70);             /* an extension pad is still down */
    pad_up(9); ticks(3); assert(sounding() == 0u && !br_smk_free.n);
    pad_down(9); assert(!br_smk_free.n); pad_down(3); ticks(3); chord_is(60, 65, 67, 70); pad_up(3); pad_up(9);   /* an ext first, then a type */
    ticks(3); assert(sounding() == 0u);
    { uint32_t n0 = host_midi_out_count; br_midi_channels[0] = 1u;
      pad_down(2); assert(host_midi_out_count == n0 + 3u); pad_up(2); assert(host_midi_out_count == n0 + 6u && host_midi_out_last_status == 0x80u);
      br_midi_channels[0] = 0u; }
    /* a key press stops it and plays its own chord */
    pad_down(2); ticks(3); assert(br_smk_free.n == 3u);
    keys(K(9)); ticks(3); assert(!br_smk_free.n); chord_is(62, 66, 69, 0);
    assert(br_smk_last_note == 62u);
    keys(0u); pad_up(2);
    /* a key held: the pad changes the key's chord, no free chord */
    keys(K(7)); pad_down(2); ticks(3); assert(!br_smk_free.n && (*br_chord_at(7u, 0u)).n == 3u); keys(0u); pad_up(2);
    /* LOCK on and FREE: the latched chord on the last root while pads are held */
    pad_tap(12); pad_tap(1); ticks(3); assert(sounding() == 0u);          /* (keys down: none; the pad tap stops again at once) */
    pad_tap(12);
    /* the arpeggiator takes it */
    clear(); br_smk_chord_style = SMK_STYLE_FREE; keys(K(7)); keys(0u);
    br_arp_on = 1u; pad_down(2); notes_are((const uint8_t[]){60, 64, 67}, 3u); assert(br_smk_free.flags == BR_CHORD_ARP);
    pad_down(1); notes_are((const uint8_t[]){60, 63, 67}, 3u);
    pad_up(2); pad_up(1); assert(br_arp_keys[0].count == 0u && !br_smk_free.n);
    br_arp_on = 0u;
    /* Chord off and a track change let it go */
    clear(); br_smk_chord_style = SMK_STYLE_FREE; keys(K(7)); keys(0u);
    pad_down(2); ticks(3); assert(br_smk_free.n == 3u && sounding() == 3u);
    tap(BTN_EDIT); ticks(3); assert(!br_smk_chord_on && !br_smk_free.n && sounding() == 0u);
    pad_up(2); tap(BTN_EDIT); assert(br_smk_chord_on && !br_smk_last_valid);
    keys(K(7)); keys(0u); pad_down(2); ticks(3); assert(br_smk_free.n == 3u);
    br_smk_track_turn(1); ticks(3); assert(!br_smk_free.n && sounding() == 0u);
    br_smk_track_turn(-1); pad_up(2); ticks(3);
    /* the style is changed back to SIMPLE while one sounds */
    clear(); br_smk_chord_style = SMK_STYLE_FREE; keys(K(7)); keys(0u); pad_down(2); assert(br_smk_free.n);
    br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 6u; tick();
    host_encoder[ENC_KNOB1] -= 1; tick(); assert(br_smk_chord_style == SMK_STYLE_ADVANCED && !br_smk_free.n);
    host_encoder[ENC_KNOB1] -= 1; tick(); pad_up(2); assert(br_smk_chord_style == SMK_STYLE_SIMPLE);
    printf("play styles ok\n");

    /* 16. Secret chords on the pads. */
    clear(); br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 0u; tick();
    br_smk_chord_secrets = 2u;
    pad_down(0); pad_down(3); keys(K(7)); chord_is(60, 67, 72, 0); assert(br_smk_chord.secrets);
    { char name[8], ext[16], notes[40]; br_smk_chord_display(name, ext, notes); assert(!strcmp(name, "C5") && !ext[0] && !strcmp(notes, "C G C")); }
    keys(0u); pad_up(0); pad_up(3);
    pad_down(2); pad_down(3); keys(K(7)); chord_is(60, 64, 68, 0); keys(0u); pad_up(2); pad_up(3);
    pad_down(1); pad_down(3); keys(K(7)); chord_is(60, 63, 65, 0);
    { char name[8], ext[16], notes[40]; br_smk_chord_display(name, ext, notes); assert(!strcmp(name, "Cm") && !strcmp(ext, "add4")); }
    keys(0u);
    pad_down(9); keys(K(7)); chord_is(60, 63, 65, 70); keys(0u); pad_up(9);       /* extensions stack */
    pad_up(1); pad_up(3);
    pad_down(3); pad_down(0); keys(K(7)); chord_is(60, 67, 72, 0); keys(0u); pad_up(0); pad_up(3);   /* either order */
    pad_down(0); pad_down(1); pad_down(3); keys(K(7)); chord_is(60, 67, 72, 0); keys(0u);            /* DIM+SUS first of the pairs */
    pad_up(0); pad_up(1); pad_up(3);
    br_smk_chord_secrets = 0u;
    pad_down(0); pad_down(3); keys(K(7)); chord_is(60, 65, 67, 0); assert(!br_smk_chord.secrets); keys(0u); pad_up(0); pad_up(3);   /* OFF: last pressed */
    br_smk_chord_secrets = 1u;                                                      /* SIMPLE: only in the SIMPLE style */
    pad_down(0); pad_down(3); keys(K(7)); chord_is(60, 67, 72, 0); keys(0u); pad_up(0); pad_up(3);
    br_smk_chord_style = SMK_STYLE_ADVANCED;
    pad_down(0); pad_down(3); keys(K(7)); chord_is(60, 65, 67, 0); assert(!br_smk_chord.secrets);
    keys(0u); pad_up(0); pad_up(3);
    br_smk_chord_secrets = 2u;                                                      /* ALL: ADVANCED re-chords a held key with a pair */
    pad_down(2); keys(K(7)); chord_is(60, 64, 67, 0);
    pad_down(3); ticks(3); chord_is(60, 64, 68, 0); keys(0u); pad_up(2); pad_up(3);
    /* LOCK latches a secret chord */
    br_smk_chord_style = SMK_STYLE_SIMPLE;
    pad_down(1); pad_down(3); pad_tap(12); pad_up(1); pad_up(3);
    keys(K(7)); chord_is(60, 63, 65, 0); keys(0u); pad_tap(12);
    printf("secret chords ok\n");

    /* 17. The CHORD PLAY screen (HOME screen 6). */
    clear(); br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u; tick();
    assert(!strcmp(br_header_title(), "CHORD"));
    fm1_in.buttons |= 1u << BTN_EDIT; host_pressed |= 1u << BTN_EDIT; ticks(500);
    assert(!strcmp(br_ui.message, "HOLD 0.8S: MORE CHORD SETTINGS"));
    ticks(400); fm1_in.buttons &= ~(1u << BTN_EDIT); host_released |= 1u << BTN_EDIT; ticks(3);
    assert(br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 6u && !strcmp(br_header_title(), "CHORD PLAY") && br_smk_chord_play_page());
    assert(br_screen_count() == 7u);
    assert(!strcmp(br_control(0).label, "STYLE") && !strcmp(br_control(1).label, "EXTENSION") &&
           !strcmp(br_control(2).label, "SECRETS") && !br_control(3).label[0]);
    assert(!strcmp(br_control(0).text, "SIMPLE") && !strcmp(br_control(1).text, "ADD NOTE") && !strcmp(br_control(2).text, "OFF"));
    host_encoder[ENC_KNOB1] += 1; tick(); assert(br_smk_chord_style == SMK_STYLE_ADVANCED && !strcmp(br_control(0).text, "ADVANCED"));
    host_encoder[ENC_KNOB1] += 1; tick(); assert(br_smk_chord_style == SMK_STYLE_FREE && !strcmp(br_control(0).text, "FREE"));
    host_encoder[ENC_KNOB1] += 5; tick(); assert(br_smk_chord_style == SMK_STYLE_FREE);
    host_encoder[ENC_KNOB2] += 1; tick(); assert(br_smk_chord_ext_add == 1u && !strcmp(br_control(1).text, "PLAY CHORD"));
    host_encoder[ENC_KNOB2] -= 3; tick(); assert(br_smk_chord_ext_add == 0u);
    host_encoder[ENC_KNOB3] += 1; tick(); assert(br_smk_chord_secrets == 1u && !strcmp(br_control(2).text, "SIMPLE") && !br_smk_chord.secrets);
    host_encoder[ENC_KNOB3] += 1; tick(); assert(br_smk_chord_secrets == 2u && !strcmp(br_control(2).text, "ALL") && br_smk_chord.secrets);
    host_encoder[ENC_KNOB4] += 3; tick(); assert(br_smk_chord_style == SMK_STYLE_FREE && br_smk_chord_secrets == 2u && br_smk_chord_ext_add == 0u);
    host_encoder[ENC_KNOB3] -= 2; tick(); assert(br_smk_chord_secrets == 0u);
    for (unsigned n = 0; (br_draw_more || br_ui.redraw) && n < 400u; ++n) br_app_tick();     /* it draws */
    { const uint8_t *ring = 0; (void)br_nav_ring(&ring); for (uint32_t i = 0; i < 3u; ++i) assert(ring[i] != BR_NAV(BR_PAGE_HOME, 6)); }
    tap(BTN_HOME); assert(br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 0u);   /* KNOB BANK returns HOME */
    br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 1u; tick();                        /* the first hold's origin is kept */
    long_press(BTN_EDIT); long_press(BTN_EDIT); assert(br_smk_chord_play_page());
    long_press(BTN_EDIT); assert(br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 1u && br_ui.screen[BR_PAGE_HOME] == 0u);
    clear();
    printf("CHORD PLAY screen ok\n");

    /* 18. The CHORD view (HOME screen 5): opened by the CHORD tap, the chord large, notes, keyboard, knob row; its
     * bands redraw only when their content changes. Whole-screen renders go to build/chord-view (PPM files). */
    {
        enum { NAME_Y = 72, NAME_H = 40, NOTES_Y = 128, NOTES_H = 16, KEYS_Y = 150, KEYS_H = 28, KNOB_Y = 196, KNOB_H = 36 };
        char name[8], ext[16];
        uint8_t list[8];
        uint32_t n, root;
        mkdir("build", 0777); mkdir("build/chord-view", 0777);
#define SETTLE() do { for (unsigned i_ = 0; (br_draw_more || br_ui.redraw) && i_ < 800u; ++i_) br_app_tick(); } while (0)
#define SHOT(file) do { char path_[96]; FILE *f_; br_draw_layout_old = 0xffffffffu; br_ui.redraw = 1u; SETTLE(); snprintf(path_, sizeof path_, "build/chord-view/%s.ppm", file); \
        f_ = fopen(path_, "wb"); assert(f_); fprintf(f_, "P6 240 240 255\n"); \
        for (unsigned i_ = 0; i_ < 240u * 240u; ++i_) { uint16_t c_ = fb[i_]; \
            fputc((c_ >> 11) * 255 / 31, f_); fputc((c_ >> 5 & 63) * 255 / 63, f_); fputc((c_ & 31) * 255 / 31, f_); } fclose(f_); } while (0)
#define POISON(x0, y0, w, h) do { for (unsigned y_ = (y0); y_ < (y0) + (h); ++y_) for (unsigned x_ = (x0); x_ < (x0) + (w); ++x_) fb[y_ * 240u + x_] = 0xA5A5u; } while (0)
        /* a poisoned rectangle that still has a poisoned pixel was not drawn since */
#define UNTOUCHED(x0, y0, w, h) untouched_((x0), (y0), (w), (h))
        clear(); br_smk_chord_on = 0u; br_smk_chord_last.valid = 0u;
        br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 1u; br_ui.screen[BR_PAGE_HOME] = 3u; tick();
        /* A tap that switches Chord mode on opens the CHORD screen, remembering where it came from. */
        tap(BTN_EDIT);
        assert(br_smk_chord_on && br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 5u && br_smk_chord_page() &&
               !strcmp(br_header_title(), "CHORD"));
        SETTLE(); SHOT("01_chord_on_no_chord_yet");
        /* C major */
        pad_down(2); keys(K(7)); keys(0u); pad_up(2); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "CM") && !ext[0] && n == 3u && list[0] == 60u && root == 60u);
        SHOT("02_c_major");
        /* A knob turn redraws its own band and nothing of the name, notes, keys or the other knobs. */
        POISON(0, NAME_Y, 240, NAME_H); POISON(0, NOTES_Y, 240, NOTES_H); POISON(0, KEYS_Y, 240, KEYS_H);
        for (unsigned k = 0; k < 4u; ++k) POISON(k * 60u, KNOB_Y, 60, KNOB_H);
        host_encoder[ENC_KNOB3] += 1; tick(); SETTLE();            /* SCALE: MINOR */
        assert(br_smk_chord_key.scale == 1u);
        assert(UNTOUCHED(0, NAME_Y, 240, NAME_H) && UNTOUCHED(0, NOTES_Y, 240, NOTES_H) && UNTOUCHED(0, KEYS_Y, 240, KEYS_H));
        assert(UNTOUCHED(0, KNOB_Y, 60, KNOB_H) && UNTOUCHED(60, KNOB_Y, 60, KNOB_H) && UNTOUCHED(180, KNOB_Y, 60, KNOB_H));
        assert(!UNTOUCHED(120, KNOB_Y, 60, KNOB_H));
        host_encoder[ENC_KNOB3] -= 1; tick(); ticks(1300); SETTLE();   /* (the active highlight times out) */
        assert(br_smk_chord_key.scale == 0u);
        /* A new chord redraws the name, notes and keys and never the knob row. */
        POISON(0, NAME_Y, 240, NAME_H); POISON(0, NOTES_Y, 240, NOTES_H); POISON(0, KEYS_Y, 240, KEYS_H);
        for (unsigned k = 0; k < 4u; ++k) POISON(k * 60u, KNOB_Y, 60, KNOB_H);
        pad_down(1); pad_down(9); keys(K(9)); keys(0u); pad_up(1); pad_up(9); SETTLE();      /* Dm7 */
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "Dm") && !strcmp(ext, "7") && n == 4u && root == 62u);
        assert(!UNTOUCHED(0, NAME_Y, 240, NAME_H) && !UNTOUCHED(0, NOTES_Y, 240, NOTES_H) && !UNTOUCHED(0, KEYS_Y, 240, KEYS_H));
        for (unsigned k = 0; k < 4u; ++k) assert(UNTOUCHED(k * 60u, KNOB_Y, 60, KNOB_H));
        SHOT("03_dm7");
        /* The same chord again changes nothing at all. */
        POISON(0, NAME_Y, 240, NAME_H); POISON(0, NOTES_Y, 240, NOTES_H); POISON(0, KEYS_Y, 240, KEYS_H);
        pad_down(1); pad_down(9); keys(K(9)); keys(0u); pad_up(1); pad_up(9); SETTLE();
        assert(UNTOUCHED(0, NAME_Y, 240, NAME_H) && UNTOUCHED(0, NOTES_Y, 240, NOTES_H) && UNTOUCHED(0, KEYS_Y, 240, KEYS_H));
        /* C# sus with the 7 pad (an extension: "m7") */
        pad_down(3); pad_down(9); keys(K(8)); keys(0u); pad_up(3); pad_up(9); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "C#sus") && !strcmp(ext, "m7") && root == 61u);
        SHOT("04_csharp_sus_m7");
        /* the 4-extension chord */
        pad_down(2); pad_down(8); pad_down(9); pad_down(10); pad_down(11); keys(K(7)); keys(0u);
        pad_up(2); pad_up(8); pad_up(9); pad_up(10); pad_up(11); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "C") && !strcmp(ext, "WTF"));
        SHOT("05_c_wtf");
        /* a JAZZ chord and a high chord whose top note folds (B major with the 9 up in the second octave) */
        pad_down(2); pad_down(9); pad_down(10); pad_down(11); keys(K(18)); keys(0u);
        pad_up(2); pad_up(9); pad_up(10); pad_up(11); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "B") && !strcmp(ext, "JAZZ"));
        SHOT("06_b_jazz_fold");
        /* the secret D5 (DIM + SUS) */
        br_smk_chord_secrets = 2u; br_smk_chord_sync();
        pad_down(0); pad_down(3); keys(K(9)); keys(0u); pad_up(0); pad_up(3); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "D5") && !ext[0] && root == 62u);
        SHOT("07_d5_secret");
        br_smk_chord_secrets = 0u; br_smk_chord_sync();
        /* the aug and the minor add4 secrets render too */
        br_smk_chord_secrets = 2u; br_smk_chord_sync();
        pad_down(1); pad_down(3); keys(K(10)); keys(0u); pad_up(1); pad_up(3); SETTLE();
        br_smk_chord_state(name, ext, list, &n, &root);
        assert(!strcmp(name, "D#m") && !strcmp(ext, "add4"));
        SHOT("08_dsharp_m_add4");
        br_smk_chord_secrets = 0u; br_smk_chord_sync();
        /* A tap that switches Chord mode OFF while the CHORD screen shows goes back to where it was. */
        tap(BTN_EDIT);
        assert(!br_smk_chord_on && br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 1u && br_ui.screen[BR_PAGE_HOME] == 3u);
        /* Chord off, the screen opened by a hold: "CHORD OFF", no lit keys. */
        long_press(BTN_EDIT); assert(!br_smk_chord_on && br_smk_chord_page()); SETTLE();
        SHOT("09_chord_off");
        { unsigned lit_px = 0;      /* no key is lit in the accent: every pixel of the strip is grey or black */
          for (unsigned y = KEYS_Y; y < KEYS_Y + KEYS_H; ++y) for (unsigned x = 0; x < 240u; ++x) {
              uint16_t c = fb[y * 240u + x]; unsigned r = c >> 11 << 3, g = (c >> 5 & 63u) << 2, b = (c & 31u) << 3;
              lit_px += (r > g + 24u || g > r + 24u || b > r + 24u || b > g + 24u) && (r + g + b > 200u);
          }
          assert(lit_px == 0u); }
        /* the CHORD PLAY screen keeps its read-out */
        long_press(BTN_EDIT); assert(br_smk_chord_play_page()); br_smk_chord_on = 1u; br_smk_chord_last.valid = 0u; br_ui.redraw = 1u; SETTLE();
        pad_down(1); pad_down(9); keys(K(9)); keys(0u); pad_up(1); pad_up(9); SETTLE();
        SHOT("10_chord_play_screen");
        br_smk_chord_on = 0u;
        long_press(BTN_EDIT); assert(br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 1u);
        /* No place on record: the OFF tap goes to HOME screen 0. */
        br_smk_chord_on = 1u; br_chord_from_valid = 0u; br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u; tick();
        tap(BTN_EDIT);
        assert(!br_smk_chord_on && br_ui.page == BR_PAGE_HOME && br_ui.screen[BR_PAGE_HOME] == 0u);
        /* A tap that switches Chord mode OFF on another page stays there; ON from HOME screen 5 stays. */
        br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 0u; br_smk_chord_on = 1u; tick();
        tap(BTN_EDIT); assert(!br_smk_chord_on && br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 0u);
        br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u; tick();
        tap(BTN_EDIT); assert(br_smk_chord_on && br_smk_chord_page());
        /* A session load that switches Chord mode on does not jump pages. */
        { br_play_settings_t ps; br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 2u; br_smk_chord_on = 0u;
          br_smk_play_settings_get(&ps); ps.chord_on = 1u; br_smk_play_settings_set(&ps);
          assert(br_smk_chord_on && br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 2u); }
        /* The widest name + extension: at scale 5, and whether the scale 3 fallback can ever trigger. */
        { int32_t widest = 0, over = 0; char wname[8] = "", wext[16] = ""; uint32_t wr = 0, wt = 0, we = 0;
          for (uint32_t r = 0; r < 12u; ++r) for (uint32_t t = 0; t <= SMK_CHORD_MADD4; ++t) for (uint32_t e = 0; e < 16u; ++e) {
              char nm[8], ex[16]; int32_t scale, w;
              smk_chord_name(r, t, e, nm, ex);
              w = br_widget_text_width_scaled(nm, 5) + (ex[0] ? 6 + br_widget_text_width_scaled(ex, 3) : 0);
              if (w > widest) { widest = w; memcpy(wname, nm, 8); memcpy(wext, ex, 16); wr = r; wt = t; we = e; }
              (void)br_chord_view_group(nm, ex, &scale);
              over += scale == 3;
          }
          printf("widest name + extension at scale 5: %d px (%s + %s; root %u type %u ext %u); groups over 228 px: %d\n",
                 (int)widest, wname, wext, wr, wt, we, (int)over);
          assert(widest > 0); }
        { char text[24]; br_control_t c; int32_t wide = 0;     /* the widest knob value at scale 2 (the column is 60 px) */
          br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 5u;
          for (uint32_t k = 0; k < 4u; ++k) {
              c = br_control(k); br_control_text(k, &c, text);
              if (br_widget_text_width_scaled(text, 2) > wide) wide = br_widget_text_width_scaled(text, 2);
              if (c.text) { int32_t w2 = br_widget_text_width_scaled(c.text, 2); if (w2 > wide) wide = w2; }
          }
          printf("widest knob value at scale 2: %d px\n", (int)wide); }
        clear(); br_smk_chord_on = 0u; br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 0u; tick();
        printf("CHORD view ok\n");
    }
    {   /* SAVE end to end with Chord mode and polyphony on: the button, the wait for silence, the store write,
         * then a cold start that loads the store gives every setting back (the device path minus the flash driver). */
        uint32_t t;
        clear();
        tap(BTN_EDIT); assert(br_smk_chord_on && wait_poly(1u, 4000u));
        br_smk_wheel_target = SMK_WHEEL_HEAT; br_smk_pad_mode = SMK_PADS_DRUMS;
        br_smk_chord_key.enabled = 1u; br_smk_chord_key.tonic = 7u; br_smk_chord_key.scale = 1u; br_smk_chord_voicing = -3;
        br_smk_chord_style = SMK_STYLE_FREE; br_smk_chord_ext_add = 1u; br_smk_chord_secrets = 2u; br_ui.octave = 1;
        br_part[0].sound.plaits_harmonics = 109u;
        pad_down(2); keys(K(7)); keys(0u); pad_up(2);                       /* a chord rings, then dies away */
        host_store[0] = 0u; host_store_len = 0u;
        br_save_button_action();
        assert(!strcmp(br_ui.message, "SAVING WHEN SILENT") && br_save_pending);
        for (t = 0u; t < 8000u && br_save_pending; ++t) tick();
        assert(!br_save_pending && !strcmp(br_ui.message, "SESSION SAVED") && host_store[0] == 1u);
        printf("SAVE with Chord mode and polyphony on: written after %u ticks\n", t);
        br_smk_chord_release_all(); br_app_init();       /* cold start: the app starts from defaults and loads the store */
        assert(br_smk_chord_on && br_smk_wheel_target == SMK_WHEEL_HEAT && br_smk_pad_mode == SMK_PADS_DRUMS);
        assert(br_smk_chord_key.enabled == 1u && br_smk_chord_key.tonic == 7u && br_smk_chord_key.scale == 1u && br_smk_chord_voicing == -3);
        assert(br_smk_chord_style == SMK_STYLE_FREE && br_smk_chord_ext_add == 1u && br_smk_chord_secrets == 2u);
        assert(br_ui.octave == 1 && br_part[0].sound.plaits_harmonics == 109u && br_part[0].sound.voice_mode == 2u);
        printf("SAVE, cold start, load: every setting back ok\n");
        br_smk_chord_on = 0u; br_ui.page = BR_PAGE_HOME; br_ui.screen[BR_PAGE_HOME] = 0u; tick();
    }
    puts("SMK-37 chord mode passed");
    return 0;
}
