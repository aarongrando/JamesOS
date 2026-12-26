/* SPDX-License-Identifier: GPL-3.0-only */
/* JCP (firmware/src/instrument_jcp.h): real frames in, real frames out. Checks the framing, HELLO, settings by
 * panel position (read, set, limits, text, not available, the panel not moving), steps of the playing pattern
 * including chords and drum lanes, the arrangement record, transport, and that a held step refuses changes.
 * Host only. */
#define DINGHY_HOST 1
#include <stdint.h>
#define FL_APP_UNIT_ID 1
static uint8_t fl_unit_id[16];
#define DINGHY_DEVICE_SAVE_TEST 1
#define FM1_PATTERN_TARGET 1
#define FM1_PATTERN_PROJECT_TARGET 1
#define main host_unused_main
volatile unsigned fm1_project_old_format_seen;
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int pp_have[12], pp_saves, pp_loads, pp_last = -1, pp_save_result = PFS_OK; static char pp_name[12][13];
int br_pp_target_scan(unsigned s, char name[13]) { if (!pp_have[s]) return PFS_EMPTY; strcpy(name, pp_name[s]); return PFS_OK; }
int br_pp_target_save(unsigned s, const char *name) { ++pp_saves; pp_last = (int)s; if (pp_save_result == PFS_OK) { pp_have[s] = 1; strcpy(pp_name[s], name); } return pp_save_result; }
int br_pp_target_load(unsigned s) { ++pp_loads; pp_last = (int)s; return PFS_OK; }
int br_pp_target_ready(void) { return 1; }
int br_pp_target_recover(int *slot) { (void)slot; return FM1_PROJECT_SAFE_EMPTY; }
int br_pp_target_init_project(void) { return PFS_OK; }

static int failures, checks;
#define CHECK(c) do { ++checks; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)
static void tick(void) { ++fm1_ms; br_app_tick(); br_jcp_watch(); }
static void run(uint32_t ms) { while (ms--) tick(); }

/* ---- a client written from the protocol description ---- */
static uint8_t reply[160]; static uint32_t reply_n, seq;
static uint32_t request_raw(uint32_t cmd, const uint8_t *body, uint32_t n, int damage)
{
    static uint8_t msg[600], wire[700]; uint32_t i, sum = 0u, w, d, length;
    msg[0] = 1u; msg[1] = 0u; msg[2] = (uint8_t)++seq; msg[3] = (uint8_t)cmd; msg[4] = (uint8_t)n; msg[5] = (uint8_t)(n >> 8);
    if (n) memcpy(msg + 6, body, n);
    for (i = 0; i < 6u + n; ++i) sum += msg[i];
    msg[6u + n] = (uint8_t)(~sum + (damage ? 1 : 0));
    wire[0] = 0x7D; wire[1] = 0x4A; wire[2] = 0x43;
    w = 3u + jcp_pack7(msg, 7u + n, wire + 3);
    for (i = 3; i < w; ++i) CHECK(wire[i] < 0x80);
    jcp_host_len = 0u;
    CHECK(br_jcp_frame(wire, w) == 1);
    if (!jcp_host_len) { reply_n = 0u; return 0xFFu; }
    CHECK(jcp_host_out[0] == 0xF0 && jcp_host_out[1] == 0x7D && jcp_host_out[2] == 0x4A && jcp_host_out[3] == 0x43 && jcp_host_out[jcp_host_len - 1u] == 0xF7);
    CHECK(jcp_host_len <= 152u);                                  /* fits the USB send queue */
    d = jcp_unpack7(jcp_host_out + 4, jcp_host_len - 5u, msg, sizeof msg);
    length = (uint32_t)msg[4] | (uint32_t)msg[5] << 8;
    CHECK(d >= 7u + length && msg[0] == 1u && (msg[1] & 3u) == 1u && msg[2] == (uint8_t)seq && msg[3] == cmd && length <= 120u);
    for (sum = 0, i = 0; i < 6u + length; ++i) sum += msg[i];
    CHECK((uint8_t)~sum == msg[6u + length]);
    memcpy(reply, msg + 6, length); reply_n = length;
    return reply[0];
}
static uint32_t request(uint32_t cmd, const uint8_t *body, uint32_t n) { return request_raw(cmd, body, n, 0); }
static int32_t r32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }
static uint32_t knob_get(uint32_t part, uint32_t lane, uint32_t page, uint32_t screen, uint32_t knob)
{ uint8_t b[5] = {(uint8_t)part, (uint8_t)lane, (uint8_t)page, (uint8_t)screen, (uint8_t)knob}; return request(0x70, b, 5); }
static uint32_t knob_set(uint32_t part, uint32_t lane, uint32_t page, uint32_t screen, uint32_t knob, int32_t v)
{ uint8_t b[9] = {(uint8_t)part, (uint8_t)lane, (uint8_t)page, (uint8_t)screen, (uint8_t)knob, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; return request(0x71, b, 9); }
static const char *label(void) { return (const char *)reply + 14; }
static const char *value_text(void) { return label() + strlen(label()) + 1u; }

int main(void)
{
    uint32_t page, part, screen0;
    br_app_init(); fm1_ms = 5000u; es_project_boot_state = 1u;
    run(3000);
    page = br_ui.page; part = br_ui.part; screen0 = br_ui.screen[BR_PAGE_ENV];

    /* frames: not ours, damaged, unknown */
    { const uint8_t other[4] = {0x7D, 0x53, 0x52, 0x01}; CHECK(br_jcp_frame(other, 4) == 0); }
    CHECK(request_raw(0x03, 0, 0, 1) == 0xFFu);                   /* a bad check: taken, never answered */
    CHECK(request(0x7F, 0, 0) == JCP_UNKNOWN_COMMAND);

    /* HELLO */
    { const uint8_t hello[8] = {0x34, 0x12, 1, 1, 1, 'T', 0, 0};
      CHECK(request(0x01, hello, 8) == JCP_OK && reply[1] == 0x34 && reply[2] == 0x12 && reply[3] == 1 && reply[4] == 1);
      CHECK(reply[5] == (BR_PRODUCT_SMK37 ? 2 : 1) && reply[6] == 23 && reply[16] == 4 && reply[19] == 64 && reply[29] == 120);
      printf("hello          -> product %u, session format %u, identity \"%s\"\n", reply[5], reply[6], (const char *)reply + 30); }

    /* The optional serial follows the NUL. Original clients get the same bytes
     * even when a new client just requested the extension. */
    { uint8_t hello[] = {0xC1,0x92,1,1,1}, legacy[sizeof reply];
      CHECK(request(0x01,hello,sizeof hello)==JCP_OK && !reply[25]);
      uint32_t n=reply_n;
      memcpy(legacy,reply,n);
      CHECK(n==31u+strlen((const char *)legacy+30u));
      hello[4]=5;
      for(unsigned fill=0;fill<=255;fill+=85){
          memset(fl_unit_id,fill,sizeof fl_unit_id);
          CHECK(request(0x01,hello,sizeof hello)==JCP_OK && reply_n==n && !memcmp(reply,legacy,n));
      }
      for(unsigned i=0;i<16;i++)fl_unit_id[i]=(uint8_t)(i*17);
      CHECK(request(0x01,hello,sizeof hello)==JCP_OK && reply_n==n+16 && reply[25]==16);
      CHECK(!memcmp(reply+n,fl_unit_id,16) && !reply[n-1]);
      fl_unit_id[15]^=0x80;
      hello[4]=7;
      CHECK(request(0x01,hello,sizeof hello)==JCP_OK && reply[25]==16 && !memcmp(reply+n,fl_unit_id,16));
      hello[4]=1;
      CHECK(request(0x01,hello,sizeof hello)==JCP_OK && reply_n==n && !memcmp(reply,legacy,n));
    }

    /* a setting on another track, from another page: amp RELEASE of track 2 */
    CHECK(knob_get(1, 0, BR_PAGE_ENV, 0, 3) == JCP_OK && !strcmp(label(), "RELEASE"));
    CHECK(knob_set(1, 0, BR_PAGE_ENV, 0, 3, 99) == JCP_OK && r32(reply + 5) == 99 && br_part[1].sound.release == 99u);
    CHECK(knob_get(1, 0, BR_PAGE_ENV, 0, 3) == JCP_OK && r32(reply + 1) == 99 && r32(reply + 5) == 0 && r32(reply + 9) == 127);
    printf("amp release 99 -> \"%s\" = \"%s\"\n", label(), value_text());
    CHECK(value_text()[0] != 0);
    CHECK(br_ui.page == page && br_ui.part == part && br_ui.screen[BR_PAGE_ENV] == screen0);
    /* limits are the knob's */
    CHECK(knob_set(1, 0, BR_PAGE_ENV, 0, 0, 9999) == JCP_OK && r32(reply + 5) == 127);
    /* a choice with its text */
    CHECK(knob_set(2, 0, BR_PAGE_FX, BR_FX_DELAY, 1, 3) == JCP_OK && r32(reply + 5) == 3);
    CHECK(knob_get(2, 0, BR_PAGE_FX, BR_FX_DELAY, 1) == JCP_OK && reply[13] == 1 && !strcmp(value_text(), "1/32D"));
    /* tempo, and refused under an external clock */
    CHECK(knob_set(0, 0, BR_PAGE_MIX, 2, 0, 133) == JCP_OK && br_bpm == 133u);
    br_midi_clock_active = 1u;
    CHECK(knob_set(0, 0, BR_PAGE_MIX, 2, 0, 90) == JCP_NOT_ALLOWED && br_bpm == 133u);
    br_midi_clock_active = 0u;
    /* not available, bad places */
    CHECK(knob_get(BR_DRUM_PART, 0, BR_PAGE_HOME, 3, 0) == JCP_NOT_AVAILABLE);
    CHECK(knob_get(0, 0, BR_PAGE_ROUTE, 2, 0) == JCP_BAD_ARGUMENT);
    CHECK(knob_get(0, 0, BR_PAGE_SCALE, 0, 0) == JCP_BAD_ARGUMENT);
    /* GLO ends at the second MIDI page. Index 9 has no knobs. */
    CHECK(knob_get(0, 0, BR_PAGE_MIX, 8, 0) == JCP_OK);
    CHECK(knob_get(0, 0, BR_PAGE_MIX, 9, 0) == JCP_BAD_ARGUMENT);
    CHECK(knob_set(0, 0, BR_PAGE_MIX, 9, 0, 1) == JCP_BAD_ARGUMENT);
    CHECK(knob_get(7, 0, BR_PAGE_ENV, 0, 0) == JCP_BAD_ARGUMENT);
    CHECK(knob_get(0, 0, BR_PAGE_ENV, 9, 0) == JCP_BAD_ARGUMENT);
    /* a title */
    { const uint8_t t[3] = {0, BR_PAGE_ENV, 0}; CHECK(request(0x72, t, 3) == JCP_OK); printf("title          -> \"%s\", %u screens\n", (const char *)reply + 1, reply[reply_n - 1u]); CHECK(reply[reply_n - 1u] == 3); }
    CHECK(br_ui.page == page && br_ui.part == part);

    /* PING moves when something changes */
    { uint32_t a, c;
      CHECK(request(0x03, 0, 0) == JCP_OK); a = reply[2] | reply[3] << 8;
      CHECK(knob_set(0, 0, BR_PAGE_ENV, 0, 1, 77) == JCP_OK);
      CHECK(request(0x03, 0, 0) == JCP_OK); c = reply[2] | reply[3] << 8;
      CHECK(a != c); }

    /* steps: write a note, a chord and a rest on track 1; read them back */
    { uint8_t w[4 + 3 * 10] = {0, 0, 4, 3,
          1, 60, 100, 16, 0, 0, 0, 0, 0, 0,          /* step 5: C4 */
          1, 62, 90, 32, 0, 50, 2, 4, 7, 0,          /* step 6: D4 with +4 +7 (a major chord), 50 %, two steps long, late by 2 */
          0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };            /* step 7: off */
      const uint8_t rd[4] = {0, 0, 4, 3}; uint8_t notes[BR_STEP_CHORD_NOTES];
      CHECK(request(0x31, w, sizeof w) == JCP_OK && reply[1] == 3 && reply[2] == 0 && reply[3] == 0 && reply[4] == 0);
      CHECK((br_part[0].step[4] & BR_STEP_ON) && BR_STEP_NOTE(br_part[0].step[4]) == 60u);
      CHECK(br_step_chord_notes(0, 5, notes) == 3u && notes[0] == 62 && notes[1] == 66 && notes[2] == 69);
      CHECK(br_step_length_get(0, 5, 0) == 32u && br_step_condition_get(0, 5, 0) == 50u);
      CHECK(!(br_part[0].step[6] & BR_STEP_ON));
      CHECK(request(0x30, rd, 4) == JCP_OK && reply[1] == 3);
      CHECK(!memcmp(reply + 2, w + 4, 10));
      CHECK(reply[12] == 1 && reply[13] == 62 && reply[14] == 90 && reply[15] == 32 && reply[17] == 50 && reply[19] == 4 && reply[20] == 7);
      CHECK(reply[22] == 0);
      /* a chord that is not in order is refused; the step keeps what it had */
      { uint8_t bad[4 + 10] = {0, 0, 4, 1, 1, 60, 100, 16, 0, 0, 0, 7, 4, 0};
        CHECK(request(0x31, bad, sizeof bad) == JCP_OK && reply[2] == JCP_BAD_ARGUMENT && BR_STEP_NOTE(br_part[0].step[4]) == 60u); } }
    /* a drum lane: a hit with an accent and a retrig on lane 3 */
    { uint8_t w[4 + 10] = {BR_DRUM_PART, 2, 0, 1, 5, 48, 110, 0, 0, 0, 0, 0x0B, 0, 0}; const uint8_t rd[4] = {BR_DRUM_PART, 2, 0, 1};
      CHECK(request(0x31, w, sizeof w) == JCP_OK && reply[2] == 0);
      CHECK((BR_STEP_HIT(br_part[BR_DRUM_PART].step[0]) >> 2 & 1u) && (BR_STEP_ACC(br_part[BR_DRUM_PART].step[0]) >> 2 & 1u) && br_seq_kit_retrig[0][2] == 0x0B);
      CHECK(request(0x30, rd, 4) == JCP_OK && reply[2] == 5 && reply[3] == 48 && reply[4] == 110 && reply[9] == 0x0B); }
    /* the step's own sound, bits 6-7 of the same byte: each choice goes in and comes back with the retrig, and the
     * other lanes of the step keep theirs. The last write leaves the step as the check above did. */
    { uint8_t w[4 + 10] = {BR_DRUM_PART, 2, 0, 1, 5, 48, 110, 0, 0, 0, 0, 0, 0, 0}; const uint8_t rd[4] = {BR_DRUM_PART, 2, 0, 1};
      uint8_t others[BR_DRUM_LANES];
      for (unsigned l = 0u; l < BR_DRUM_LANES; ++l) others[l] = br_seq_kit_retrig[0][l];
      for (unsigned code = 4u; code--;) {
          w[4 + 7] = (uint8_t)(code << 6 | 0x0Bu);
          CHECK(request(0x31, w, sizeof w) == JCP_OK && reply[2] == JCP_OK && br_seq_kit_retrig[0][2] == w[4 + 7]);
          CHECK(request(0x30, rd, 4) == JCP_OK && !memcmp(reply + 2, w + 4, JCP_STEP_BYTES));
          for (unsigned l = 0u; l < BR_DRUM_LANES; ++l) if (l != 2u) CHECK(br_seq_kit_retrig[0][l] == others[l]);
      } }
    /* a held step refuses remote changes */
    br_ui.step_edit_active = 1u; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u;
    if (br_seq_step_edit()) { CHECK(knob_set(1, 0, BR_PAGE_ENV, 0, 3, 5) == JCP_BUSY && br_part[1].sound.release == 99u); }
    br_ui.step_edit_active = 0u; br_ui.page = page;

#ifdef BR_PATTERN_SONG
    /* the arrangement: read, add two blocks, read back; a broken record is refused */
    { uint8_t song[80]; uint8_t broken[80];
      CHECK(request(0x38, 0, 0) == JCP_OK && reply_n == 81u);
      memcpy(song, reply + 1, 80); memcpy(broken, song, 80);
      song[0] = 2; song[16] = (uint8_t)(br_ps_state.active | (3u << 4)); song[17] = (uint8_t)(br_ps_state.active | (1u << 4));
      CHECK(request(0x39, song, 80) == JCP_OK && br_ps_state.song_length == 2u && br_ps_state.entry[0].bars == 4u && br_ps_state.entry[1].bars == 2u);
      CHECK(request(0x38, 0, 0) == JCP_OK && !memcmp(reply + 1, song, 80));
      broken[0] = 1; broken[16] = 0xFF;
      CHECK(request(0x39, broken, 80) == JCP_NOT_ALLOWED && br_ps_state.song_length == 2u); }
    CHECK(request(0x34, 0, 0) == JCP_OK && reply[1] == br_ps_state.active);

#endif
    /* transport and state */
    { const uint8_t start = 1, stop = 0;
      CHECK(request(0x40, &start, 1) == JCP_OK && br_playing == 1u);
      CHECK(request(0x41, 0, 0) == JCP_OK && reply[1] == 1 && reply[7] == br_ui.part && reply[8] == br_ui.page);
      CHECK(reply_n == 20u && reply[12] == br_step_pos[0] && reply[15] == br_step_pos[3] && reply[16] == br_ui.lane && reply[17] == 0);
      CHECK((uint32_t)(reply[18] | reply[19] << 8) == br_bpm);
      CHECK(request(0x40, &stop, 1) == JCP_OK && br_playing == 0u); }
    run(200);
    CHECK(br_ui.page == page && br_ui.part == part);
    /* SOUND: names of the bank, and loading one on a track (the browser's own data); a track keeps its level */
    { uint8_t q[2] = {0, 1}, far[2] = {0, 200}, kit[2] = {BR_DRUM_PART, 0};
      uint32_t level = br_part[0].sound.level;
      CHECK(request(0x73, q, 2) == JCP_OK && reply[1] == BR_BANK_COUNT && !strcmp((const char *)reply + 2, br_bank[1].name));
      CHECK(request(0x73, kit, 2) == JCP_OK && reply[1] == BR_KIT_BANK_COUNT);
      CHECK(request(0x73, far, 2) == JCP_BAD_ARGUMENT && request(0x74, far, 2) == JCP_BAD_ARGUMENT);
      CHECK(request(0x74, q, 2) == JCP_OK && br_part[0].sound.preset == BR_FIRST_PLAITS + br_bank[1].model && br_part[0].sound.level == level);
      CHECK(request(0x74, kit, 2) == JCP_OK); run(50); }
    /* ENGINE: the engines a track takes, by place in its list; setting one changes the engine and nothing else */
    { uint8_t now[1] = {0}, name[2] = {0, 22}, far[2] = {0, 24}, kit[1] = {BR_DRUM_PART}, kit_far[2] = {BR_DRUM_PART, 1}, none[1] = {BR_PARTS};
      br_sound_t before = br_part[0].sound;
      uint32_t at = before.preset - BR_FIRST_PLAITS;
      CHECK(request(0x45, now, 1) == JCP_OK && reply[1] == at && reply[2] == BR_PLAITS_MODEL_COUNT && reply[3] == before.preset && reply[4] == at &&
            !strcmp((const char *)reply + 5, br_sound_name(before.preset)));
      CHECK(request(0x45, name, 2) == JCP_OK && reply[1] == 22 && reply[3] == BR_FIRST_PLAITS + 22u && reply[4] == at && !strcmp((const char *)reply + 5, "SNARE"));
      CHECK(br_part[0].sound.preset == before.preset);                       /* asking for a name sets nothing */
      CHECK(request(0x45, far, 2) == JCP_BAD_ARGUMENT && request(0x46, far, 2) == JCP_BAD_ARGUMENT && request(0x46, now, 1) == JCP_BAD_ARGUMENT);
      CHECK(request(0x45, none, 1) == JCP_BAD_ARGUMENT);
      CHECK(request(0x46, name, 2) == JCP_OK && reply[1] == 22 && reply[4] == 22 && reply[3] == BR_FIRST_PLAITS + 22u && !strcmp((const char *)reply + 5, "SNARE"));
      before.preset = BR_FIRST_PLAITS + 22u;
      CHECK(!memcmp(&before, &br_part[0].sound, sizeof before));              /* every other setting of the sound is as it was */
      name[1] = (uint8_t)at;
      CHECK(request(0x46, name, 2) == JCP_OK && br_part[0].sound.preset == BR_FIRST_PLAITS + at);
      CHECK(request(0x45, kit, 1) == JCP_OK && reply[1] == 0 && reply[2] == 1 && reply[3] == BR_KIT_PLAITS && !strcmp((const char *)reply + 5, "PLAITS KIT"));
      CHECK(request(0x46, kit_far, 2) == JCP_BAD_ARGUMENT && br_part[BR_DRUM_PART].sound.preset == BR_KIT_PLAITS); }
    /* DRUM_VOICE: the sound of a drum lane, one of three; the kit's other settings stay */
    { uint8_t lane[1] = {1}, clap[2] = {1, 1}, rim[2] = {1, 2}, brush[2] = {1, 3}, far[2] = {1, 4}, none[1] = {BR_DRUM_LANES}, tom[2] = {3, 2};
      br_sound_t before = br_part[BR_DRUM_PART].sound;
      uint32_t was = br_drum_lane_choice(before.drum_voice_mask, 1u);
      CHECK(request(0x47, lane, 1) == JCP_OK && reply[1] == was && reply[2] == 4 && reply[3] == was && !strcmp((const char *)reply + 4, br_drum_voice_label(before.drum_voice_mask, 1u)));
      CHECK(request(0x47, clap, 2) == JCP_OK && reply[1] == 1 && reply[3] == was && !strcmp((const char *)reply + 4, "CLAP"));
      CHECK(request(0x47, tom, 2) == JCP_OK && !strcmp((const char *)reply + 4, "TOM"));
      CHECK(request(0x47, brush, 2) == JCP_OK && reply[1] == 3 && !strcmp((const char *)reply + 4, "BRUSH"));   /* the fourth sound */
      CHECK(br_part[BR_DRUM_PART].sound.drum_voice_mask == before.drum_voice_mask);
      CHECK(request(0x47, far, 2) == JCP_BAD_ARGUMENT && request(0x48, far, 2) == JCP_BAD_ARGUMENT && request(0x47, none, 1) == JCP_BAD_ARGUMENT && request(0x48, lane, 1) == JCP_BAD_ARGUMENT);
      CHECK(request(0x48, rim, 2) == JCP_OK && reply[1] == 2 && reply[3] == 2 && !strcmp((const char *)reply + 4, "RIM"));
      CHECK(br_drum_lane_choice(br_part[BR_DRUM_PART].sound.drum_voice_mask, 1u) == 2u && br_drum_lane_choice(br_part[BR_DRUM_PART].sound.drum_voice_mask, 0u) == br_drum_lane_choice(before.drum_voice_mask, 0u));
      before.drum_voice_mask = br_part[BR_DRUM_PART].sound.drum_voice_mask;
      CHECK(!memcmp(&before, &br_part[BR_DRUM_PART].sound, sizeof before));
      { uint8_t knob[5] = {BR_DRUM_PART, 0, BR_PAGE_ROUTE, 3, 1};            /* the KIT LEVEL screen labels the lane with it */
        CHECK(request(0x70, knob, 5) == JCP_OK && !strcmp((const char *)reply + 14, "RIM")); }
      rim[1] = (uint8_t)was;
      CHECK(request(0x48, rim, 2) == JCP_OK && br_part[BR_DRUM_PART].sound.drum_voice_mask == (br_part[BR_DRUM_PART].sound.drum_voice_mask & BR_DRUM_CHOICE_MASK) && br_drum_lane_choice(br_part[BR_DRUM_PART].sound.drum_voice_mask, 1u) == was);
      }
    /* PANEL: the page shown moves on request; a screen that does not exist is refused and nothing moves */
    { uint8_t go[4] = {1, 0, BR_PAGE_ENV, 1}, bad[4] = {1, 0, BR_PAGE_ENV, 9}, far[4] = {9, 0, 0, 0};
      CHECK(request(0x42, go, 4) == JCP_OK && br_ui.part == 1u && br_ui.page == BR_PAGE_ENV && br_ui.screen[BR_PAGE_ENV] == 1u);
      CHECK(request(0x42, bad, 4) == JCP_BAD_ARGUMENT && br_ui.part == 1u && br_ui.screen[BR_PAGE_ENV] == 1u);
      CHECK(request(0x42, far, 4) == JCP_BAD_ARGUMENT && request(0x42, go, 3) == JCP_BAD_ARGUMENT);
      CHECK(request(0x41, 0, 0) == JCP_OK && reply[7] == 1u && reply[8] == BR_PAGE_ENV && reply[9] == 1u); }
    /* MIXER: mutes and solos read and set as on the panel; bits outside the tracks and the drums are refused */
    { uint8_t set[4] = {0x02, 0x01, 0x05, 0x02}, clear[4] = {0, 0, 0, 0}, bad[4] = {0x10, 0, 0, 0}, far[4] = {0, 0, 0x10, 0};
      CHECK(request(0x43, 0, 0) == JCP_OK && reply_n == 5u && reply[1] == 0 && reply[2] == 0 && reply[3] == 0 && reply[4] == 0);
      CHECK(request(0x43, set, 4) == JCP_OK && reply[1] == 0x02 && reply[2] == 0x01 && reply[3] == 0x05 && reply[4] == 0x02);
      CHECK(br_part[1].sound.mute == 1u && br_part[0].sound.mute == 0u && br_solo_mask == 1u && br_kit_mute_mask == 5u && br_kit_solo_mask == 2u);
      CHECK(request(0x43, bad, 4) == JCP_BAD_ARGUMENT && request(0x43, far, 4) == JCP_BAD_ARGUMENT && request(0x43, set, 3) == JCP_BAD_LENGTH);
      CHECK(br_part[1].sound.mute == 1u && br_kit_mute_mask == 5u);
      run(50);
      CHECK(request(0x43, clear, 4) == JCP_OK && reply[1] == 0 && br_part[1].sound.mute == 0u && br_solo_mask == 0u && br_kit_mute_mask == 0u && br_kit_solo_mask == 0u); }
    /* MODES: polyphony of a synth track and Chord mode, read and set as the panel's button combinations set them */
    { uint8_t on[3] = {0, 1, 1}, off[3] = {0, 1, 0}, far[3] = {0, BR_SYNTH_PARTS, 1}, what[3] = {2, 0, 1}, much[3] = {0, 0, 2}, chord[3] = {1, 0, 1}, nochord[3] = {1, 0, 0};
      CHECK(request(0x44, 0, 0) == JCP_OK && reply_n == 4u);
#if BR_POLY_UI
      CHECK(reply[2] == (1u << BR_SYNTH_PARTS) - 1u);
      CHECK(request(0x44, on, 3) == JCP_OK && (reply[1] & 2u) && br_part[1].sound.voice_mode == 2u);
      CHECK(request(0x44, off, 3) == JCP_OK && !(reply[1] & 2u) && br_part[1].sound.voice_mode == 1u);
#else
      CHECK(reply[1] == 0u && reply[2] == 0u && request(0x44, on, 3) == JCP_NOT_AVAILABLE);
#endif
      CHECK(request(0x44, far, 3) == JCP_BAD_ARGUMENT && request(0x44, what, 3) == JCP_BAD_ARGUMENT && request(0x44, much, 3) == JCP_BAD_ARGUMENT && request(0x44, on, 2) == JCP_BAD_LENGTH);
#if BR_PRODUCT_SMK37
      CHECK(request(0x44, 0, 0) == JCP_OK && reply[3] == 0u);
      CHECK(request(0x44, chord, 3) == JCP_OK && reply[3] == 1u && br_smk_chord_on);
      CHECK(request(0x44, chord, 3) == JCP_OK && reply[3] == 1u && br_smk_chord_on);        /* on again: still on */
      CHECK(request(0x44, nochord, 3) == JCP_OK && reply[3] == 0u && !br_smk_chord_on);
      { uint8_t home[4] = {0, 0, BR_PAGE_HOME, 0}; CHECK(request(0x42, home, 4) == JCP_OK); }   /* (Chord mode moved the panel) */
#else
      CHECK(request(0x44, 0, 0) == JCP_OK && reply[3] == 2u && request(0x44, chord, 3) == JCP_NOT_AVAILABLE);
#endif
      run(50); }
    /* NOTICES: asked for with flag 2 of HELLO. A knob a hand turns, a lane whose steps change, the transport and the
     * mutes are told; what the client does itself is not; a change of another kind is told as OTHER. */
    { const uint8_t hello[] = {0x34, 0x12, 1, 1, 3, 't', 0}, plain[] = {0x34, 0x12, 1, 1, 1, 't', 0};
      const uint8_t *w; uint8_t m[160], go[4] = {0, 0, BR_PAGE_ENV, 0}, home[4] = {0, 0, BR_PAGE_HOME, 0};
      uint32_t n, d, seen;
#define NEXT() ((n = jcp_host_notice_take(&w)) ? (d = jcp_unpack7(w + 4, n - 5u, m, sizeof m), (void)d, m[3]) : 0u)
#define DRAIN() do { while (jcp_host_notice_take(&w)) { } } while (0)
      br_playing = 0u; run(50);
      CHECK(request(0x01, plain, sizeof plain) == JCP_OK && (jcp_r32(reply + 8) & 0x10000));
      run(400); CHECK(!jcp_host_notice_take(&w));                                  /* not asked for: silence */
      CHECK(request(0x42, home, 4) == JCP_OK);
      CHECK(request(0x01, hello, sizeof hello) == JCP_OK); run(100); DRAIN();
      /* a hand turns knob 0 of the page shown: KNOB with the place and the value the screen shows */
      { br_control_t c = br_control(0); int32_t before = c.value;
        br_control_turn(0, c.value < c.high ? 1 : -1); c = br_control(0); run(60);
        CHECK(NEXT() == 0x71u && (m[1] & 3u) == 2u && m[6] == JCP_OK && m[7] == br_ui.part && m[9] == BR_PAGE_HOME && m[11] == 0u && jcp_r32(m + 12) == c.value && c.value != before);
        run(400); CHECK(!jcp_host_notice_take(&w)); }                               /* told once, and no OTHER after it */
      /* the client turns a knob itself: nothing is told back */
      { uint8_t set[9] = {0, 0, BR_PAGE_ENV, 0, 0, 40, 0, 0, 0};
        CHECK(request(0x71, set, 9) == JCP_OK); run(400); CHECK(!jcp_host_notice_take(&w)); }
      /* a step changed on the unit: STEPS names the lane */
      { uint8_t rec[JCP_STEP_BYTES] = {1, 62, 90, 16, 0, 0, 0, 0, 0, 0};
        CHECK(jcp_step_write(1u, 0u, 2u, rec) == JCP_OK); run(400);
        seen = 0u; while (NEXT()) if (m[3] == 0x30u && m[7] == 1u && m[8] == 0u) ++seen;
        CHECK(seen == 1u); }
      /* the client writes steps itself: nothing is told back */
      { uint8_t wr[4 + JCP_STEP_BYTES] = {2, 0, 5, 1, 1, 64, 100, 16, 0, 0, 0, 0, 0, 0};
        CHECK(request(0x31, wr, sizeof wr) == JCP_OK); run(400); CHECK(!jcp_host_notice_take(&w)); }
      /* the panel moves, the transport starts: STATE, with the same body as the answer to STATE */
      CHECK(request(0x42, go, 4) == JCP_OK); run(60);
      CHECK(NEXT() == 0x41u && m[6 + 8] == BR_PAGE_ENV);
      br_playing = 1u; run(60); CHECK(NEXT() == 0x41u && m[6 + 1] == 1u);
      { uint32_t k; seen = 0u; for (k = 0u; k < 8u; ++k) { br_step_pos[0] = (br_step_pos[0] + 1u) % 16u; run(125); while (NEXT()) { CHECK(m[3] == 0x41u); ++seen; } } }   /* the sequence moves, a step every 125 ms */
      CHECK(seen >= 3u && seen <= 5u);                                             /* four times a second while it plays */
      br_playing = 0u; run(60); CHECK(NEXT() == 0x41u && m[6 + 1] == 0u); run(400); DRAIN();
      /* a mute on the panel: MIXER */
      br_part[2].revision++; br_part[2].sound.mute = 1u; br_part[2].revision++; run(60);
      CHECK(NEXT() == 0x43u && m[7] == 0x04u); run(400); CHECK(!jcp_host_notice_take(&w));
      br_part[2].revision++; br_part[2].sound.mute = 0u; br_part[2].revision++; run(400); DRAIN();
#if BR_POLY_UI
      /* a track's polyphony switched on the panel: MODES */
      { uint8_t was = br_part[0].sound.voice_mode;
        br_part[0].revision++; br_part[0].sound.voice_mode = was == 2u ? 1u : 2u; br_part[0].revision++; run(60);
        CHECK(NEXT() == 0x44u && ((m[7] & 1u) != 0u) == (was != 2u)); run(400); CHECK(!jcp_host_notice_take(&w));
        br_part[0].revision++; br_part[0].sound.voice_mode = was; br_part[0].revision++; run(400); DRAIN(); }
#endif
      /* something no notice covers (a sound loaded on the unit): OTHER, once */
      br_part[0].revision++; br_part[0].sound.release ^= 5u; br_part[0].revision++; run(600);
      seen = 0u; while (NEXT()) if (m[3] == 0x03u) ++seen;
      CHECK(seen == 1u);
      /* a silent client: the notices stop */
      run(4500); br_control_turn(0, 1); run(200); CHECK(!jcp_host_notice_take(&w) && !br_jcp.notices);
      /* an updater frame ends them until the next HELLO */
      CHECK(request(0x01, hello, sizeof hello) == JCP_OK); run(60); br_jcp_quiet(); br_control_turn(0, -1); run(200);
      CHECK(!jcp_host_notice_take(&w)); }
    /* project slots: the SAVE menu's own save and load, asked for by the protocol */
    { const uint8_t hello[8] = {0x34, 0x12, 1, 1, 1, 'T', 0, 0}; uint8_t q[13] = {4, 'D', 'A', 'W', 'N', ' ', '1'};
      CHECK(request(0x01, hello, 8) == JCP_OK && (reply[10] & 0x10u));                     /* capability 0x100000 */
      CHECK(reply[11] & 0x02u);                                                            /* capability 0x2000000: engines and drum lane sounds */
      CHECK(request(0x50, 0, 0) == JCP_OK && reply[1] == 0 && reply[2] == 12 && reply_n == 3);
      /* SILENCE: what SAVE does before it acts, so a held or stuck note cannot keep the store shut to USB */
      CHECK(reply[11] & 0x04u);                                                            /* capability 0x4000000 */
      CHECK(request(0x53, q, 1) == JCP_BAD_LENGTH);
      br_key_down(0u, 1); run(30); CHECK(!br_engine_quiet());
      br_playing = 1u; CHECK(request(0x53, 0, 0) == JCP_PLAYER_ACTIVE && !br_engine_quiet()); br_playing = 0u;
      es.mode = 1; CHECK(request(0x53, 0, 0) == JCP_BUSY && !br_engine_quiet()); es.mode = 0;
      CHECK(request(0x53, 0, 0) == JCP_OK && reply_n == 1 && br_engine_quiet() && br_fx_quiet() && !br_ui.held_note[0]);
      CHECK(request(0x53, 0, 0) == JCP_OK); run(50);                                       /* nothing sounds: still OK */
      q[0] = 12; CHECK(request(0x51, q, 1) == JCP_BAD_ARGUMENT && request(0x52, q, 1) == JCP_BAD_ARGUMENT);
      q[0] = 4;  CHECK(request(0x51, q, 0) == JCP_BAD_LENGTH && request(0x51, q, 2) == JCP_BAD_LENGTH);
      q[1] = 'd'; CHECK(request(0x52, q, 7) == JCP_BAD_ARGUMENT); q[1] = 'D';              /* a character the panel cannot enter */
      CHECK(request(0x51, q, 1) == JCP_NOT_ALLOWED && reply[1] == 0 && !strcmp((const char *)reply + 2, "NO PROJECT") && !pp_loads);
      br_playing = 1u; CHECK(request(0x52, q, 7) == JCP_PLAYER_ACTIVE && request(0x51, q, 1) == JCP_PLAYER_ACTIVE && !pp_saves); br_playing = 0u; run(50);
      es.mode = 1; CHECK(request(0x52, q, 7) == JCP_BUSY && !pp_saves); es.mode = 0;       /* the SAVE menu is open on the unit */
      CHECK(request(0x52, q, 7) == JCP_OK && reply[1] == 5 && reply[2] == 0 && pp_saves == 1 && pp_last == 4 && !strcmp(pp_name[4], "DAWN 1      "));
      CHECK(es.current == 4 && !es.mode && !es.error[0] && br_recording == 0u);
      CHECK(request(0x52, q, 1) == JCP_OK && pp_saves == 2 && !strcmp(pp_name[4], "DAWN 1      "));    /* no name: the slot keeps its own */
      q[0] = 7; CHECK(request(0x52, q, 1) == JCP_OK && reply[1] == 8 && pp_saves == 3 && !strcmp(pp_name[7], "SLOT 08     "));
      pp_save_result = PFS_FULL; q[0] = 9;
      CHECK(request(0x52, q, 1) == JCP_NOT_ALLOWED && reply[1] == 8 && !strcmp((const char *)reply + 2, "STORE FULL") && !es.error[0] && es.current == 7);
      pp_save_result = PFS_OK;
      q[0] = 4; CHECK(request(0x51, q, 1) == JCP_OK && reply[1] == 5 && pp_loads == 1 && pp_last == 4 && es.current == 4 && !es.mode && !es.pending);
      CHECK(request(0x50, 0, 0) == JCP_OK && reply[1] == 5);
      /* a slot whose data cannot be read: saved over only when the request says so, as the menu asks OVERWRITE? */
      { uint32_t before = pp_saves;
        es_directory[6].state = 3; es_directory[6].old = 0; q[0] = 6;
        CHECK(request(0x52, q, 1) == JCP_NOT_ALLOWED && !strcmp((const char *)reply + 2, "USED DATA") && pp_saves == before && !es.error[0]);
        CHECK(request(0x52, q, 7) == JCP_NOT_ALLOWED && pp_saves == before);                 /* a name does not stand for the confirm */
        es_directory[6].old = 1;
        CHECK(request(0x52, q, 1) == JCP_NOT_ALLOWED && !strcmp((const char *)reply + 2, "OLD FORMAT") && pp_saves == before);
        q[0] = 6 | 0x40; CHECK(request(0x51, q, 1) == JCP_BAD_ARGUMENT);                     /* the flag belongs to PROJECT_SAVE only */
        CHECK(request(0x52, q, 1) == JCP_OK && reply[1] == 7 && pp_saves == before + 1 && pp_last == 6 && !strcmp(pp_name[6], "SLOT 07     "));
        es_directory[6].old = 0;
        q[0] = 4 | 0x40; CHECK(request(0x52, q, 1) == JCP_OK && pp_last == 4 && pp_saves == before + 2);   /* harmless on a readable slot */
        q[0] = 12 | 0x40; CHECK(request(0x52, q, 1) == JCP_BAD_ARGUMENT); }
      es_project_boot_state = 0u; es_directory[2].state = 0; q[0] = 2;
      CHECK(request(0x51, q, 1) == JCP_NOT_ALLOWED && !strcmp((const char *)reply + 2, "STORE LOCKED") && pp_loads == 1);
      { uint32_t before = pp_saves; CHECK(request(0x52, q, 1) == JCP_NOT_ALLOWED && pp_saves == before); }
      es_project_boot_state = 1u;
      printf("project slots  -> save 5 \"%s\", load 5, refusals worded\n", pp_name[4]); }
    /* SPEED (28 Nov 2026): capabilities, PING counters, many knobs per exchange, every step that is on in one
     * streamed request, the session record in large parts. */
    { const uint8_t hello[8] = {0x34, 0x12, 1, 1, 1, 'S', 0, 0};
      uint32_t caps;
      CHECK(request(0x01, hello, 8) == JCP_OK);
      caps = (uint32_t)jcp_r32(reply + 8);
      CHECK(!(caps & 0x80u) && !(caps & 0x200u) && (caps & 0x100u) && (caps & 0x200000u) && (caps & 0x400000u) && (caps & 0x800000u));
      CHECK(request(0x03, 0, 0) == JCP_OK && reply_n == 9u);                                    /* PING: dropped requests, lost replies */
      /* KNOB_GET_MANY with text: the same values and texts as one KNOB_GET each */
      { uint8_t q[2 + 4 * 5] = {1, 4}, k; int32_t v[4]; char t[4][32]; uint32_t at;
        for (k = 0; k < 4; ++k) { uint8_t *a = q + 2 + k * 5; a[0] = 0; a[1] = 0; a[2] = BR_PAGE_ENV; a[3] = 0; a[4] = k;
          CHECK(knob_get(0, 0, BR_PAGE_ENV, 0, k) == JCP_OK); v[k] = r32(reply + 1); strcpy(t[k], value_text()); }
        CHECK(request(0x75, q, sizeof q) == JCP_OK && reply[1] == 4u);
        for (at = 2u, k = 0; k < 4; ++k) {
          CHECK(reply[at] == JCP_OK && r32(reply + at + 1) == v[k] && !strcmp((const char *)reply + at + 5, t[k]));
          at += 5u + (uint32_t)strlen((const char *)reply + at + 5) + 1u; }
        CHECK(at == reply_n);
        q[0] = 0; CHECK(request(0x75, q, sizeof q) == JCP_OK && reply[1] == 4u && reply_n == 2u + 4u * 5u);   /* no text: 5 bytes each */
        q[1] = 5; CHECK(request(0x75, q, sizeof q) == JCP_BAD_LENGTH); q[1] = 4; }
      /* a bad address answers for itself; a knob with no setting too; the rest still answer */
      { uint8_t q[2 + 3 * 5] = {0, 3, 0, 0, BR_PAGE_ENV, 0, 0,   9, 0, 0, 0, 0,   3, 0, BR_PAGE_HOME, 3, 0};
        CHECK(request(0x75, q, sizeof q) == JCP_OK && reply[1] == 3u && reply[2] == JCP_OK && reply[7] == JCP_BAD_ARGUMENT && reply[8] == JCP_NOT_AVAILABLE && reply_n == 9u); }
      /* many asked with text: as many as fit, the count says how many */
      { uint8_t q[2 + 40 * 5]; uint32_t k; q[0] = 1; q[1] = 40;
        for (k = 0; k < 40u; ++k) { uint8_t *a = q + 2 + k * 5; a[0] = (uint8_t)(k % 3u); a[1] = 0; a[2] = BR_PAGE_ENV; a[3] = 0; a[4] = (uint8_t)(k % 4u); }
        CHECK(request(0x75, q, sizeof q) == JCP_OK && reply[1] >= 3u && reply[1] < 40u && reply_n <= 120u);
        q[0] = 0; CHECK(request(0x75, q, sizeof q) == JCP_OK && reply[1] == 23u); }               /* (120 - 2) / 5 */
      /* KNOB_SET_MANY: applied in order, limited like the knob, each kept value answered; the panel does not move */
      { uint32_t pg = br_ui.page, pt = br_ui.part;
        uint8_t q[2 + 3 * 9] = {1, 3,  1, 0, BR_PAGE_ENV, 0, 0, 30, 0, 0, 0,   1, 0, BR_PAGE_ENV, 0, 3, 200, 0, 0, 0,   0, 0, BR_PAGE_MIX, 2, 0, 0x2C, 1, 0, 0};
        CHECK(request(0x76, q, sizeof q) == JCP_OK && reply[1] == 3u);
        CHECK(reply[2] == JCP_OK && r32(reply + 3) == 30);
        CHECK(knob_get(1, 0, BR_PAGE_ENV, 0, 0) == JCP_OK && r32(reply + 1) == 30 && knob_get(1, 0, BR_PAGE_ENV, 0, 3) == JCP_OK && r32(reply + 1) == 127);
        CHECK(knob_get(0, 0, BR_PAGE_MIX, 2, 0) == JCP_OK && r32(reply + 1) == 240);              /* 300 BPM kept as 240 */
        CHECK(br_ui.page == pg && br_ui.part == pt);
        { uint32_t was = br_ui.page; br_ui.step_edit_active = 1u; br_ui.page = BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ] = 0u;
          if (br_seq_step_edit()) CHECK(request(0x76, q, sizeof q) == JCP_BUSY);
          br_ui.step_edit_active = 0u; br_ui.page = was; } }
      /* STEPS_SPARSE: every step that is on, in order, over as many parts as it takes, under one sequence number */
      { uint8_t wr[4 + 20 * JCP_STEP_BYTES], q[4] = {255, 0x7F, 0, 0}; const uint8_t *w; uint8_t m[160]; uint32_t k, n, d, parts = 0u, got = 0u, more = 1u, last_lane = 0u, last_step = 0u, order = 1u;
        for (k = 0; k < 3u; ++k) { memset(wr, 0, sizeof wr); wr[0] = (uint8_t)k; wr[1] = 0; wr[2] = 0; wr[3] = 20;
          for (n = 0; n < 20u; ++n) { uint8_t *r = wr + 4 + n * JCP_STEP_BYTES; if (n % 2u == 0u) { r[0] = 1; r[1] = (uint8_t)(48 + n); r[2] = 100; r[3] = 16; } }
          CHECK(request(0x31, wr, sizeof wr) == JCP_OK); }
        while (jcp_host_notice_take(&w)) { }
        CHECK(request(0x36, q, 4) == JCP_OK);
        for (;;) {   /* the first part is the reply; the next ones arrive as the queue has room */
          if (!parts) { memcpy(m + 6, reply, reply_n); n = reply_n; }
          else { uint32_t tries = 0u; while (!(n = jcp_host_notice_take(&w)) && tries++ < 50u) run(1);
                 if (!n) break; d = jcp_unpack7(w + 4, n - 5u, m, sizeof m); (void)d;
                 CHECK(m[3] == 0x36u && m[2] == (uint8_t)seq && (m[1] & 3u) == 1u); n = (uint32_t)m[4] | (uint32_t)m[5] << 8; }
          CHECK(m[6] == JCP_OK && m[8] == (uint8_t)parts);
          for (k = 9u; k + 12u <= 6u + n; k += 12u) {
            if (m[k] < last_lane || (m[k] == last_lane && got && m[k + 1] <= last_step)) order = 0u;
            last_lane = m[k]; last_step = m[k + 1]; ++got; CHECK(m[k + 2] & 1u); }
          ++parts; more = m[7] & 1u;
          if (!more) break; }
        CHECK(!more && order && parts >= 2u);
        { uint32_t expect = 0u, lane, s; uint8_t r[JCP_STEP_BYTES];
          for (lane = 0u; lane < 7u; ++lane) for (s = 0u; s < BR_STEPS; ++s) { jcp_step_read(lane < 3u ? lane : BR_DRUM_PART, lane < 3u ? 0u : lane - 3u, s, r); expect += r[0] & 1u; }
          CHECK(got == expect && got >= 30u);
          printf("sparse steps   -> %u steps that are on in %u parts\n", got, parts); }
        q[0] = 7; CHECK(request(0x36, q, 4) == JCP_BAD_ARGUMENT);  /* another pattern: not reachable yet */
        q[0] = 255; q[1] = 0x80; CHECK(request(0x36, q, 4) == JCP_BAD_ARGUMENT); }
      /* SESSION_READ: the whole record in parts of 112, the same bytes as a capture */
      { static br_session_t want; static uint8_t got[sizeof(br_session_t)]; uint32_t off = 0u, total = 0u;
        CHECK(br_capture(&want));
        while (off < sizeof(br_session_t)) {
          uint32_t c = sizeof(br_session_t) - off > 112u ? 112u : (uint32_t)(sizeof(br_session_t) - off);
          uint8_t q[3] = {(uint8_t)off, (uint8_t)(off >> 8), (uint8_t)c};
          if (request(0x60, q, 3) != JCP_OK) break;
          total = (uint32_t)reply[3] | (uint32_t)reply[4] << 8;
          CHECK(reply[5] == c && reply_n == 6u + c && ((uint32_t)reply[1] | (uint32_t)reply[2] << 8) == JCP_SESSION_FORMAT);
          memcpy(got + off, reply + 6, c); off += c; }
        CHECK(off == sizeof(br_session_t) && total == sizeof(br_session_t) && !memcmp(got, &want, sizeof want));
        { uint8_t q[3] = {0, 0, 113}; CHECK(request(0x60, q, 3) == JCP_BAD_ARGUMENT); }
        printf("session read   -> %u bytes in %u parts\n", total, (total + 111u) / 112u); } }
    printf("jcp: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
