/* OCT- + SAVE: every track's sound goes back to the saved project's while the sequencer plays.
 * The real foreground UI on the host, with the project store replaced by counters. */
#define DINGHY_HOST 1
#define DINGHY_DEVICE_SAVE_TEST 1
#define FM1_PATTERN_TARGET 1
#define FM1_PATTERN_PROJECT_TARGET 1
#define ES_STORAGE_FEEDBACK_SYNC() lcd_sync()
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
volatile unsigned fm1_project_old_format_seen;
static unsigned saves, loads, inits, checks;
int br_pp_target_ready(void){return 1;}
int br_pp_target_scan(unsigned s,char name[13]){(void)s;(void)name;return PFS_EMPTY;}
int br_pp_target_recover(int *slot){(void)slot;return FM1_PROJECT_SAFE_EMPTY;}
int br_pp_target_save(unsigned s,const char *name){(void)s;(void)name;saves++;return PFS_OK;}
int br_pp_target_load(unsigned s){(void)s;loads++;return PFS_OK;}
int br_pp_target_init_project(void){inits++;return PFS_OK;}
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static void tick(void){++fm1_ms;br_app_tick();}
static void press(unsigned k){fm1_in.buttons|=1u<<k;host_pressed|=1u<<k;tick();}
static void release(unsigned k){fm1_in.buttons&=~(1u<<k);host_released|=1u<<k;tick();}
static void tap(unsigned k){press(k);release(k);}
static void reload(void){press(BTN_OCT_DOWN);tap(BTN_SAVE);release(BTN_OCT_DOWN);}

/* Settings a player turns, on every track, the kit and the master; `seed` picks the values. */
static void turn_sounds(uint32_t seed)
{
    for (uint32_t p = 0u; p < BR_PARTS; ++p) {
        volatile br_sound_t *s = &br_part[p].sound;
        uint32_t v = (seed * 13u + p * 7u) % 100u;
        s->timbre = 10u + v; s->color = 20u + v; s->plaits_harmonics = 5u + v; s->level = 27u + v; s->pan = 14u + v;
        s->attack = v; s->decay = 3u + v; s->filter = 1u + v; s->filter_resonance = v / 2u; s->filter_env_depth = (int32_t)v - 50;
        s->drive = v; s->delay = 100u - v; s->reverb = v / 3u; s->tune = (int32_t)(v % 12u) - 6;
        br_part[p].mod.amount = (int32_t)v - 40; br_part[p].mod.lfo[0].rate = 9u + v; br_part[p].mod.lfo[1].depth = v;
        br_part[p].mod.route[0].amount = (int32_t)v - 30; br_part[p].mod.route[0].enabled = seed & 1u;
        br_part[p].mod.route[BR_ROUTES].source = 1u + (seed + p) % 2u; br_part[p].mod.route[BR_ROUTES].target = 1u + (seed + p) % 3u;
        br_part[p].mod.route[BR_ROUTES].amount = (int32_t)v - 60; br_part[p].mod.route[BR_ROUTES].enabled = 1u;
        br_part[p].mod.route[BR_ROUTES + 1u].amount = 20 - (int32_t)v; br_part[p].mod.route[BR_ROUTES + 1u].enabled = (seed + p) & 1u;
        br_part[p].fx.delay_feedback = 20u + v; br_part[p].fx.mod_rate = v; br_part[p].fx.drive_gain = 11u + v;
        br_part_pending[p].delay_tone = (uint8_t)(v + 5u); br_part_pending[p].lfo_fade_in[1] = (uint8_t)v;
        br_part[p].arp_rate = 1u + seed % 3u; br_part[p].arp_gate = 30u + v / 2u;
        if (p < BR_SYNTH_PARTS) { s->portamento = v; s->glide_mode = seed % 3u; s->amp_mode = seed & 1u; s->lpg_gate = v % 32u; }
    }
    for (uint32_t l = 0u; l < BR_DRUM_LANES; ++l) {
        br_part[BR_DRUM_PART].lane_level[l] = 40u + (seed * 5u + l * 9u) % 80u;
        br_part[BR_DRUM_PART].sound.drum_voice_mask =
            br_drum_set_lane_choice(br_part[BR_DRUM_PART].sound.drum_voice_mask, l, (seed + l) % 4u);
        {   /* each lane's PITCH, DECAY and TONE (KIT SHAPE) */
            volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
            kit->drum_lane_tune = br_drum_set_lane_shape(kit->drum_lane_tune, l, (int32_t)((seed * 7u + l * 5u) % 49u) - 24);
            kit->drum_lane_decay = br_drum_set_lane_shape(kit->drum_lane_decay, l, (int32_t)((seed + l * 3u) % 11u) - 5);
            kit->drum_lane_tone = br_drum_set_lane_shape(kit->drum_lane_tone, l, (int32_t)((seed * 3u + l) % 11u) - 5);
        }
    }
    br_part[BR_DRUM_PART].sound.drum_snap = 30u + seed % 60u;
    br_master.fx.filter = 30u + seed % 90u; br_master.fx.heat_amount = seed % 100u; br_master.comp.threshold = 20u + seed % 80u;
    br_master.reverb_size = 10u + seed % 100u; br_master.reverb_decay = 5u + seed % 110u;
    br_master.reverb_engine = seed & 1u ? BR_REVERB_HALL : BR_REVERB_ROOM;
    br_master.global_lfo.rate = 12u + seed % 100u; br_master.global_lfo.depth = seed % 90u;
    br_global_lfo_sync_div = (uint8_t)(seed % 5u);
}
/* What a reload must leave alone. */
static void turn_the_rest(uint32_t seed)
{
    br_bpm = 90u + seed % 60u; br_swing = seed % 40u;
    br_part[0].sound.mute = seed & 1u; br_part[2].sound.mute = !(seed & 1u);
    br_part[1].sound.voice_mode = 1u + (seed & 1u);
    br_part[0].length = 8u + seed % 40u; br_part[1].division = seed % 3u; br_part[2].arp_latch = seed & 1u;
    br_part[0].step[seed % 16u] = BR_NOTE_STEP(48u + seed % 24u, 100u);
    br_part[BR_DRUM_PART].step[(seed + 3u) % 16u] ^= 1u;
    br_kit_mute_mask = seed % 16u;
    br_midi_channels[0] = (uint8_t)(1u + seed % 8u);
    br_ui.octave = (int8_t)(seed % 3u) - 1;
    /* 1.1 keeps CLOCK SOURCE = SEND and USB AUDIO = FULL in bits of track 1's route-enable bytes, beside
     * its two patches: a reload must leave them as they are. */
    br_midi_clock_out = (uint8_t)(seed & 1u); br_midi_clock_enabled = 0u; br_midi_clock_hand = 0u;
#if defined(BR_USB_AUDIO_FULL) && BR_USB_AUDIO_FULL
    fm1_usb_audio_full = (uint8_t)((seed >> 1) & 1u);
#endif
}
/* In a record, the bits a reload takes from the saved sounds. Of a track's route-enable bytes only the
 * enable bit and the two patches' 38 bits; the bits after them are 1.1's CLOCK SOURCE and USB AUDIO. */
static void saved_bytes(uint8_t take[sizeof(br_session_t)])
{
    memset(take, 0, sizeof(br_session_t));
    for (uint32_t sec = 0u; sec < BR_V17_FIELD_SECTIONS; ++sec) {
        const br_v17_section_t *d = &br_v17_sections[sec];
        for (uint32_t rep = 0u; rep < d->repeat; ++rep)
            for (uint32_t i = d->first_row; i < (uint32_t)d->first_row + d->rows; ++i) {
                uint32_t n = br_v17_range_size(&br_v17_ranges[br_v17_rows[i].range]);
                for (uint32_t k = 0u; k < br_v17_rows[i].count; ++k) {
                    if (!br_saved_sound_row(i)) continue;
                    memset(take + br_v17_wire_at(i, rep, k), 0xff, n);
                    if (i == BR_V17_ROW(T, route_enabled)) {
                        uint8_t m = 1u;
                        for (uint32_t j = 0u; j < 7u; ++j) if (k * 7u + j < 38u) m |= (uint8_t)(1u << (1u + j));
                        take[br_v17_wire_at(i, rep, k)] = m;
                    }
                    /* a lane_mute byte: the lane's DECAY and TONE are sound; its mute (bit 0) is left alone */
                    if (i == BR_V17_ROW(K, lane_mute)) take[br_v17_wire_at(i, rep, k)] = 0xfeu;
                }
            }
    }
    memset(take + br_v17_wire_at(BR_V17_ROW(K, spare_kit), 0u, 0u), 0xff, BR_SYNTH_PARTS * 2u);   /* glide, amp mode, gate */
}
static br_session_t saved, turned, after;
static uint8_t take[sizeof(br_session_t)];
/* Save point reached with the live settings in `saved`; turn everything, reload, compare every byte. */
static void turn_reload_check(uint32_t seed, const char *what)
{
    uint32_t sound_bytes = 0u, kept_bytes = 0u, changed = 0u;
    unsigned s0 = saves, l0 = loads, i0 = inits;
    turn_sounds(seed); turn_the_rest(seed);
    br_load_preset(0u, BR_FIRST_PLAITS + (br_part[0].sound.preset - BR_FIRST_PLAITS + 5u) % BR_PLAITS_MODEL_COUNT);
    CHECK(br_capture(&turned));
    for (uint32_t i = 0u; i < sizeof saved; ++i) if (take[i] && saved.b[i] != turned.b[i]) ++changed;
    if (changed <= 100u) printf("changed %u\n", changed);
    CHECK(changed > 100u);                     /* the turning really moved the sounds */
    { uint32_t at = br_v17_wire_at(BR_V17_ROW(T, route_enabled), 0u, BR_V17_CLOCK_SEND_BIT / 7u);
      CHECK(((turned.b[at] >> (1u + BR_V17_CLOCK_SEND_BIT % 7u)) & 1u) == (seed & 1u)); }
    br_playing = 1u;
    reload();
    CHECK(br_playing == 1u && !es.mode && saves == s0 && loads == l0 && inits == i0);
    CHECK(!strcmp(br_ui.message, "SOUNDS RELOADED"));
    CHECK(br_capture(&after));
    for (uint32_t i = 0u; i < sizeof saved; ++i) {
        uint8_t want = (uint8_t)((saved.b[i] & take[i]) | (turned.b[i] & (uint8_t)~take[i]));
        if (after.b[i] != want) { printf("FAIL %s: byte %u is %u, want %u (%s)\n", what, i, after.b[i], want, take[i] ? "saved" : "left alone"); exit(1); }
        if (take[i]) ++sound_bytes; else ++kept_bytes;
    }
    checks += sizeof saved;
    CHECK(br_midi_clock_out == (seed & 1u) && !br_midi_clock_enabled);
#if defined(BR_USB_AUDIO_FULL) && BR_USB_AUDIO_FULL
    CHECK(fm1_usb_audio_full == ((seed >> 1) & 1u));
#endif
    br_playing = 0u;
    printf("%s: %u sound bytes back, %u other bytes untouched, %u had been turned\n", what, sound_bytes, kept_bytes, changed);
}
int main(void)
{
    br_app_init(); fm1_ms = 2000; es_project_boot_state = 1; es.current = 0; es_directory[0].state = 1; strcpy(es_directory[0].name, "TEST");
    saved_bytes(take);
    /* Before any save or load: the sounds the instrument started with. */
    CHECK(br_capture(&saved));
    turn_reload_check(3u, "after start");
    /* A quick-save makes the live sounds the saved ones. */
    turn_sounds(11u); turn_the_rest(11u);
    tap(BTN_SAVE); tap(BTN_SAVE); CHECK(saves == 1u && !es.mode);
    CHECK(br_capture(&saved));
    turn_reload_check(24u, "after SAVE");
    turn_reload_check(57u, "a second time");
    /* So does a load (the store is a counter here: the live settings stand for the loaded project). */
    turn_sounds(31u);
    es.mode = 2; es.pending = 1; es.target = 1; es.choice = 1; tap(BTN_SAVE); CHECK(loads == 1u && !es.mode);
    CHECK(br_capture(&saved));
    turn_reload_check(40u, "after LOAD");
    /* And a new project. */
    turn_sounds(8u);
    es.mode = 2; es.pending = 2; es.choice = 1; tap(BTN_SAVE); CHECK(inits == 1u && !es.mode);
    CHECK(br_capture(&saved));
    turn_reload_check(77u, "after INIT");
    /* SAVE alone still opens the menu, REC + SAVE still quick-saves, and with a step held nothing reloads. */
    tap(BTN_SAVE); CHECK(es.mode == 1); tap(BTN_HOME); CHECK(!es.mode);
    es.current = 0; es_directory[0].state = 1;   /* INIT left no current slot */
    press(BTN_REC); tap(BTN_SAVE); release(BTN_REC); CHECK(saves == 2u && !br_recording);
    CHECK(br_capture(&saved));
    turn_sounds(19u); CHECK(br_capture(&turned));
    br_ui.step_edit_active = 1u; reload(); br_ui.step_edit_active = 0u;
    CHECK(br_capture(&after) && !memcmp(&after, &turned, sizeof after) && !es.mode && saves == 2u);
    /* The octave key did its shift duty only: no octave change, no mute. */
    { int8_t octave = br_ui.octave; reload(); CHECK(br_ui.octave == octave); }
    printf("sound reload: %u checks pass\n", checks);
    return 0;
}
