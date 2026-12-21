/* SPDX-License-Identifier: GPL-3.0-only */
/* Host fixture for the SMK-37 Pro control dispatcher. Hardware inputs and LED SPI stubbed. */
#define DINGHY_HOST 1
#define MIDI_OUT_TEST_CAPTURE 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
enum { SMK_BTN_LEFT = 14, SMK_BTN_RIGHT, SMK_BTN_FADER_BANK, SMK_BTN_REPEAT };
enum { SMK_NPAD=16, SMK_KEY_F3=5 };
static const uint8_t SMK_WHITE_NOTE[16]={0,2,4,6,7,9,11,12,14,16,18,19,21,23,24,26};
static uint8_t SMK_BUTTON_PHYSICAL[19],fm1_led[19];
static uint16_t smk_pad_down,hits;
static uint32_t rgb[16];
/* Only the hardware-facing declarations use this stand-in for fm1_in. */
static uint8_t smk_key_velocity[37];
static struct { unsigned buttons, frames, adc_ok, pedal, wheel[2]; uint8_t fader[4]; } scan;
static struct { unsigned mode; } menu;
static uint16_t smk_pad_snapshot(uint16_t *h,uint8_t *v){ *h=smk_pad_down;memset(v,100,16);return hits; }
static uint32_t smk_pad_tick_get(uint32_t i){return 0;}
static uint32_t smk_key_tick(uint32_t i){return 0;}
static void padled_set(unsigned i,unsigned r,unsigned g,unsigned b){rgb[i]=(r<<16)|(g<<8)|b;}
static void padled_flush(void){}
#define fm1_in scan
#define es menu
#include "../firmware/src/smk37/smk37_panel.c"
#undef es
#undef fm1_in
static void sample(uint16_t press,uint16_t held,unsigned button){
    uint32_t k=0,edges=0;
    hits=press;smk_pad_down=held;fm1_ms+=30;
    br_smk_controls(button,0,&k,&edges,0,0);
    br_smk_pad_lights();
    assert(!k && !edges);
}
/* Feed real piano and pad scans into the shared button/step dispatcher as on device. */
static void grid_scan(uint64_t piano, uint16_t pads, uint32_t buttons)
{
    static uint64_t previous;
    uint64_t struck = piano & ~previous;
    uint32_t keys = (uint32_t)(piano >> 5) & 0x7ffffffu, edges = (uint32_t)(struck >> 5) & 0x7ffffffu;
    uint16_t outer = (piano & 31u) | ((piano >> 32) << 5);
    uint16_t new_outer = (struck & 31u) | ((struck >> 32) << 5);
    hits = pads & ~smk_pad_down;
    smk_pad_down = pads;
    previous = piano;
    fm1_ms += 10;
    host_pressed = buttons & ~fm1_in.buttons;
    host_released = fm1_in.buttons & ~buttons;
    scan.buttons = fm1_in.buttons = buttons;
    br_smk_controls(host_pressed, host_released, &keys, &edges, outer, new_outer);
    fm1_in.notes = keys;
    host_note_pressed = edges;
    br_app_tick();
}

static void expect_notes(unsigned step, const uint8_t *expected, unsigned count, unsigned velocity)
{
    uint8_t notes[BR_STEP_CHORD_NOTES];
    assert(br_step_chord_notes(0, step, notes) == count);
    assert(!memcmp(notes, expected, count));
    assert(BR_STEP_VEL(br_part[0].step[step]) == velocity);
}

static void keyboard_groups(void)
{
    br_ui.part = br_ui.step_bank = br_ui.octave = 0;
    br_ui.page = BR_PAGE_SEQ;
    br_ui.screen[BR_PAGE_SEQ] = 0;
    br_part[0].length = 16;
    for (unsigned i = 0; i < BR_STEPS; ++i) br_part[0].step[i] = 0;
    memset(smk_key_velocity, 72, sizeof smk_key_velocity);
    /* Every physical switch must play once, set the default and release its own voice. */
    for (unsigned i = 0; i < 37; ++i) {
        unsigned slot = i < 5 ? 27+i : i < 32 ? 37+i-5 : i;
        unsigned sent = host_midi_out_count;
        smk_key_velocity[i] = 80+i;
        grid_scan(1ull << i, 0, 0);
        assert(br_ui.held_note[slot] == 49+i && br_kb.n == 1);
        assert(br_ui.seq_default[0][0].note == 48+i && br_ui.seq_default[0][0].velocity == 80+i);
        grid_scan(0, 0, 0);
        assert(!br_ui.held_note[slot] && !br_kb.held);
        assert(host_midi_out_count == sent + 2 && host_midi_out_last_status == 0x80);
    }
    /* A low C major crosses the low split in one scan. A pad takes it without another key edge. */
    smk_key_velocity[0] = 123;
    grid_scan(0x91, 0, 0);
    grid_scan(0x91, 1, 0);
    grid_scan(0, 0, 0);
    expect_notes(0, (uint8_t[]){48,52,55}, 3, 123);
    /* A held pad follows a rolled group across the high split, even if the middle key lifts. */
    grid_scan(0, 2, 0);
    grid_scan(1ull << 31, 2, 0);
    grid_scan((1ull << 31) | (1ull << 32), 2, 0);
    grid_scan((1ull << 32) | (1ull << 36), 2, 0);
    grid_scan(0, 0, 0);
    expect_notes(1, (uint8_t[]){79,80,84}, 3, 116);
    /* Neither an overwide chord nor a switch to SAVE leaves a held group behind. */
    grid_scan(1ull | (1ull << 36), 0, 0);
    assert(br_kb.n == 1 && !strcmp(br_ui.message, "CHORD TOO WIDE"));
    menu.mode = 1;
    grid_scan(1ull | (1ull << 36), 0, 0);
    assert(!br_kb.held && !br_ui.held_note[27] && !br_ui.held_note[36]);
    menu.mode = 0;
    grid_scan(0, 0, 0);
    puts("PASS all 37 physical keys, both chord splits, stored notes, hardest velocity and releases");
}

static void chord_entry(void)
{
    const uint32_t chord = 1u << BTN_EDIT, oct_up = 1u << BTN_OCT_UP, oct_down = 1u << BTN_OCT_DOWN;
    const uint64_t keys = (1ull << 28) | (1ull << 31) | (1ull << 35);
    uint32_t before = br_part[0].step[0], defaults = br_ui.seq_default[0][0].note;
    assert(!br_ui.chord_entry && !br_smk_chord_on);
    grid_scan(0, 0, chord); grid_scan(0, 1, chord);
    assert(br_ui.chord_entry && !br_step_press_pending() && !(br_ui.mode_pending & chord));
    fm1_ms += 900; grid_scan(0, 0, chord); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry && br_ui.chord_entry_step == 0 && br_part[0].step[0] == before);
    assert(!br_smk_chord_on && br_seq_grid_page());
    br_smk_pad_lights(); assert(rgb[0] == 0x181818);
    /* The editor auditions exactly the notes entered, with no ARP, chord expansion or live recording. */
    br_smk_chord_on = br_arp_on = br_recording = 1;
    unsigned sent = host_midi_out_count;
    grid_scan(keys, 0, 0);
    assert(!br_ui.held_arp[35] && !br_record_key_generation[35]);
    expect_notes(0, (uint8_t[]){76,79,83}, 3, 115);
    grid_scan(0, 0, 0);
    assert(host_midi_out_count == sent+6 && !br_part[0].step[2]);
    br_smk_chord_on = br_arp_on = br_recording = 0;
    assert(br_ui.seq_default[0][0].note == defaults);
    grid_scan(0, 0, oct_up); grid_scan(0, 0, 0);
    assert(br_ui.octave == 1 && !br_ui.step_bank && br_ui.chord_entry);
    grid_scan(1, 0, 0); grid_scan(0x91, 0, 0); grid_scan(0, 0, 0);
    expect_notes(0, (uint8_t[]){60,64,67}, 3, 123);
    grid_scan(0, 0, oct_down); grid_scan(0, 0, 0);
    assert(br_ui.octave == 0 && br_ui.chord_entry);
    /* Another active pad retargets. An empty one is refused, never placed. */
    grid_scan(0, 2, 0); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry_step == 1 && br_ui.cursor == 1);
    grid_scan(0, 4, 0); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry_step == 1 && !br_part[0].step[2] && !strcmp(br_ui.message, "NO NOTE ON STEP"));
    grid_scan(0x91, 0, 0);
    grid_scan(0x91, 0, chord);
    assert(!br_ui.chord_entry && strstr(br_ui.message,"STORED"));
    assert(!br_ui.held_note[27] && !br_ui.held_note[31] && !br_ui.held_note[39]);
    grid_scan(0, 0, 0);
    assert(!br_smk_chord_on);
    expect_notes(1, (uint8_t[]){48,52,55}, 3, 123);
    /* Empty pad at entry, simultaneous gesture and both release orders. */
    grid_scan(0, 4, chord); grid_scan(0, 0, 0);
    assert(!br_ui.chord_entry && !br_smk_chord_on && !br_part[0].step[2]);
    grid_scan(0, 1, chord); grid_scan(0, 1, 0); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry);
    grid_scan(keys, 0, 0); grid_scan(keys, 0, 1u << SMK_BTN_RIGHT);
    assert(!br_ui.chord_entry && !br_ui.held_note[35] && br_ui.part == 1);
    grid_scan(0, 0, 0); grid_scan(0, 0, 1u << SMK_BTN_LEFT); grid_scan(0, 0, 0);
    assert(br_ui.part == 0);
    grid_scan(0, 1, chord); grid_scan(0, 0, 0);
    grid_scan(0, 0, 1u << BTN_HOME); grid_scan(0, 0, 0);
    assert(!br_ui.chord_entry && !br_seq_grid_page());
    br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0;
    grid_scan(0, 1, chord); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry);
    menu.mode = 1; grid_scan(0, 0, 0); menu.mode = 0;
    assert(!br_ui.chord_entry);
    /* A removed target must not be recreated by the next note, even in the second bank. */
    br_part[0].length = 32;
    br_ui.step_bank = 1;
    br_part[0].step[31] = BR_NOTE_STEP(60, 80);
    grid_scan(0, 0x8000, chord); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry && br_ui.chord_entry_step == 31);
    grid_scan(0, 0, oct_up); grid_scan(0, 0, 0);
    assert(br_ui.chord_entry && br_ui.step_bank == 1 && br_ui.octave == 1);
    br_part[0].step[31] = 0;
    grid_scan(keys, 0, 0); grid_scan(0, 0, 0);
    assert(!br_ui.chord_entry && !br_part[0].step[31]);
    br_ui.step_bank = br_ui.octave = 0;
    /* Pad first still exposes CHORD / EXTEND / VOICING / SPREAD. */
    grid_scan(0, 1, 0); grid_scan(0, 1, chord);
    assert(!br_ui.chord_entry && br_ui.step_chord_page);
    grid_scan(0, 1, 0); grid_scan(0, 0, 0);
    assert(!br_smk_chord_on);
    puts("PASS latched Chord Entry, audition, octave, retarget, empty pad, exit and pad-first chord knobs");
}

static void bank_knobs(void)
{
    const uint32_t bank = 1u << BTN_HOME, globe = 1u << BTN_GLO;
    const uint32_t p = BR_DRUM_PART;
    br_ui.part = p;
    br_load_preset(p, BR_KIT_PLAITS);
    br_part[p].length = BR_STEPS;
    br_ui.step_bank = 0;
    for (unsigned page = 0; page < 3; ++page) {
        br_ui.page = page ? BR_PAGE_ROUTE : BR_PAGE_SEQ;
        br_ui.screen[br_ui.page] = page ? page + 2u : 0u;
        /* KIT LEVEL and KIT SHAPE always edit the kit, even when a synth is selected. */
        br_ui.part = page ? 0 : p;
        uint32_t synth = br_part[0].sound.preset;
        uint32_t filter = br_master.fx.filter;
        for (unsigned lane = 0; lane < 4; ++lane) {
            br_ui.lane = lane ? lane - 1 : 1;
            uint32_t old = br_part[p].sound.drum_voice_mask;
            uint32_t choice = br_drum_lane_choice(old, lane);
            uint32_t decay = br_part[p].sound.drum_lane_decay;
            uint32_t level = br_part[p].lane_level[2];
            uint32_t velocity = br_ui.seq_default[p][lane].velocity;
            grid_scan(0, 0, bank);
            host_encoder[ENC_KNOB1] = lane ? 1 : -1;
            grid_scan(0, 0, bank);
            assert(br_ui.lane == lane && br_master.fx.filter == filter);
            for (unsigned n = 1; n <= 4; ++n) {
                host_encoder[ENC_KNOB3] = 1;
                grid_scan(0, 0, n == 4 ? 0 : bank);
                uint32_t want = (choice+n) & 3u;
                assert(br_part[p].sound.drum_voice_mask == br_drum_set_lane_choice(old, lane, want));
                assert(br_part[p].sound.drum_lane_decay == decay && br_part[p].lane_level[2] == level);
                assert(br_ui.seq_default[p][lane].velocity == velocity && br_part[0].sound.preset == synth);
            }
            assert(br_ui.page == (page ? BR_PAGE_ROUTE : BR_PAGE_SEQ) && !br_ui.mode_pending);
        }
    }
    /* A simultaneous pad hit and K7 turn, or a final detent at release, belongs to the hit. */
    br_ui.part = p; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0;
    br_ui.step_bank = 2; br_ui.lane = 3;
    const uint32_t step = 32 + 9;
    uint32_t mask = br_part[p].sound.drum_voice_mask, base = br_drum_lane_choice(mask, 3);
    br_part[p].step[step] = 15; br_seq_kit_retrig[step][3] = 19;
    grid_scan(0, 0, bank);
    host_encoder[ENC_KNOB3] = 1;
    grid_scan(0, 512, bank);
    assert(br_ui.step_edit_active && br_ui.step_press_step == step);
    assert(br_drum_step_choice(base, br_seq_kit_retrig[step][3]) == ((base+1)&3u));
    assert((br_seq_kit_retrig[step][3] & 63u) == 19);
    host_encoder[ENC_KNOB3] = -1;
    grid_scan(0, 0, 0);
    assert(br_seq_kit_retrig[step][3] == 19 && br_part[p].step[step] == 15);
    assert(br_part[p].sound.drum_voice_mask == mask && br_seq_grid_page());
    grid_scan(0, 512, 0); grid_scan(0, 512, bank);
    host_encoder[ENC_KNOB3] = 2;
    grid_scan(0, 512, bank);
    grid_scan(0, 512, 0); grid_scan(0, 0, 0);
    assert(br_drum_step_choice(base, br_seq_kit_retrig[step][3]) == ((base+2)&3u));
    assert((br_seq_kit_retrig[step][3] & 63u) == 19 && br_part[p].sound.drum_voice_mask == mask);
    /* A filter sweep here must not alter the selected lane or the open step's pitch. */
    br_master.fx.filter = 41;
    uint32_t note = br_ui.seq_default[p][3].note;
    grid_scan(0, 0, globe); host_encoder[ENC_KNOB1] = 1; grid_scan(0, 0, 0);
    assert(br_master.fx.filter == 42 && br_ui.lane == 3 && br_ui.seq_default[p][3].note == note);
    assert(br_ui.page == BR_PAGE_MIX && br_ui.screen[BR_PAGE_MIX] == 1);
    grid_scan(0, 0, globe); host_encoder[ENC_KNOB1] = 1; grid_scan(0, 0, 0);
    assert(br_master.fx.filter == 64 && br_ui.screen[BR_PAGE_MIX] == 1);
    br_ui.page = BR_PAGE_FX; br_ui.screen[BR_PAGE_FX] = 0; br_ui.part = 0;
    uint32_t first = br_control(0).value, model = br_part[0].sound.preset;
    grid_scan(0, 0, bank); host_encoder[ENC_KNOB1] = -1; grid_scan(0, 0, bank);
    assert(br_master.fx.filter == 63 && br_control(0).value == first && br_ui.filter_cue);
    host_encoder[ENC_KNOB3] = 1; grid_scan(0, 0, 0);
    assert(br_part[0].sound.preset == br_next_melodic_preset(model, 1) && br_ui.page == BR_PAGE_FX);
    puts("PASS KNOB BANK quick edits, 4 lanes x 4 sounds, pad holds and master filter navigation");
}

static void retrigger_release(void)
{
    const uint32_t p = BR_DRUM_PART, repeat = 1u << SMK_BTN_REPEAT;
    br_ui.part = p;
    br_ui.page = BR_PAGE_SEQ;
    br_ui.step_bank = br_ui.screen[BR_PAGE_SEQ] = br_ui.lane = 0;
    br_part[p].step[0] = br_part[p].step[1] = 1u;
    br_seq_kit_retrig[0][0] = br_seq_kit_retrig[1][0] = 19;
    uint32_t mask = br_part[p].sound.drum_voice_mask;
    uint32_t base = br_drum_lane_choice(mask, 0);
    grid_scan(0, 0, repeat); grid_scan(0, 0, 0);
    assert(br_retrig_page());
    /* The last detent belongs to the pad until the release is processed, even with KNOB BANK. */
    for (unsigned shifted = 0; shifted <= 1; ++shifted) {
        grid_scan(0, 1, shifted << BTN_HOME);
        assert(br_retrig_editing() && br_ui.retrig_step == 0);
        host_encoder[ENC_KNOB3] = shifted ? -1 : 1;
        grid_scan(0, 0, 0);
        assert(!br_retrig_editing() && br_retrig_page());
        assert(br_part[p].sound.drum_voice_mask == mask);
        assert((br_seq_kit_retrig[0][0] & 63u) == 19);
        assert(br_drum_step_choice(base, br_seq_kit_retrig[0][0]) == ((base + 1u - shifted) & 3u));
    }
    /* A direct handoff from one pad to the next targets the new hit. */
    grid_scan(0, 1, 0);
    host_encoder[ENC_KNOB3] = 1;
    grid_scan(0, 2, 0);
    assert(br_retrig_editing() && br_ui.retrig_step == 1);
    assert(br_seq_kit_retrig[0][0] == 19 && br_seq_kit_retrig[1][0] != 19);
    grid_scan(0, 0, 0);
    assert(!br_retrig_editing() && br_part[p].sound.drum_voice_mask == mask);
    host_encoder[ENC_KNOB3] = 1;
    grid_scan(0, 0, 0);
    assert(br_drum_lane_choice(br_part[p].sound.drum_voice_mask, 0) == ((base+1u)&3u));
    puts("PASS RETRIGGER last detent on release, direct pad handoff and lane edit after release");
}

int main(void){
    br_app_init();fm1_ms=5000;
    br_ui.part=0;br_ui.page=BR_PAGE_HOME;br_ui.screen[BR_PAGE_HOME]=0;
    br_smk_pad_mode=SMK_PADS_DRUMS;
    /* One scan can release four lanes. An overlapping pad keeps its own lane held. */
    for (unsigned lane = 0; lane < 4; ++lane) br_midi_channel_set(BR_SYNTH_PARTS+lane, 11+lane);
    unsigned start = host_midi_out_count;
    sample(15,15,0); assert(host_midi_out_count == start+4);
    sample(0,0,0); assert(host_midi_out_count == start+8 && host_midi_out_last_status == 0x8d);
    sample(8,8,0); sample(128,136,0); /* lane four, two hits */
    start = host_midi_out_count;
    sample(0,128,0); assert(host_midi_out_count == start);
    sample(0,0,0); assert(host_midi_out_count == start+1 && host_midi_out_last_status == 0x8d);

    /* Entering the pinned grid releases the note without arming the carried pad. */
    br_midi_channel_set(BR_SYNTH_PARTS+1,16);
    sample(32,32,0);assert(host_midi_out_last_status==0x9f);
    br_plock_pin=1;sample(0,32,0);assert(!br_smk_lock_held() && host_midi_out_last_status==0x8f);
    unsigned before=host_midi_out_count;
    sample(0,0,0);sample(32,32,0);assert(br_smk_lock_held());
    br_panel_turn(0,2);sample(0,0,0);
    assert(rgb[5]==0x010906 && host_midi_out_count==before);
    br_part[0].step[5]=BR_NOTE_STEP(60u,100u);sample(0,0,0);assert(rgb[5]==0x01120c);
    br_ui.cursor=5;sample(0,0,0);assert(rgb[5]==0x180c02);
    /* The pinned grid takes precedence over punch, and SAVE releases it. */
    br_smk_pad_mode=SMK_PADS_PUNCH;sample(32,32,0);assert(br_smk_lock_held() && !br_punch_effect);
    menu.mode=1;sample(0,32,0);assert(!br_plock_pin && !br_smk_lock_held());
    menu.mode=0;sample(0,0,0);
    /* Physical bank presses keep the lane faders through KIT SHAPE. */
    scan.adc_ok=999;
    sample(0,0,1u<<SMK_BTN_FADER_BANK);assert(br_gate_page());
    sample(0,0,1u<<SMK_BTN_FADER_BANK);assert(br_shape_page());
    sample(0,0,1u<<SMK_BTN_FADER_BANK);assert(br_ui.page==BR_PAGE_MIX);
    keyboard_groups();
    chord_entry();
    bank_knobs();
    retrigger_release();
    puts("PASS SMK routing, MIDI release, lock-only / hit / cursor LEDs, punch exclusion, SAVE and fader cycle");
}
