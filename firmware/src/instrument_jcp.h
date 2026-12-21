/* SPDX-License-Identifier: GPL-3.0-only */
/* JamesOS Control Protocol (JCP), a first working part: a computer reads and changes the instrument's
 * settings, steps and arrangement while it plays, over USB-MIDI SysEx. Test branch; the protocol is described
 * in the jamesos-control repo (spec/PROTOCOL.md). This file is included by dinghy.c after the UI.
 *
 *   br_jcp_frame(p, n)   a received SysEx (the bytes between F0 and F7); 1 = it was ours (7D 4A 43 ...)
 *
 * Rules kept here: flash is written only by PROJECT_SAVE and PROJECT_LOAD, which run the SAVE menu's own save
 * and load of a slot with all of its checks (owner's decision, 26 Nov 2026); a setting goes through the panel's own knob code
 * (br_control / br_control_turn) with the page, screen, track and lane put in place and put back, so limits
 * and side effects are the knob's and the panel does not move; changes are refused while a step is held or
 * edited by hand. Replies are sent only when the USB queue has room: the instrument never waits on a client.
 *
 * Frame: F0 7D 4A 43 pack7(version, kind | client << 2, sequence, command, length u16, body, check) F7.
 * Commands answered (bodies in the handlers below):
 *   01 HELLO  03 PING  41 STATE  40 TRANSPORT
 *   70 KNOB_GET  71 KNOB_SET  72 TITLE          settings by panel position (experimental range)
 *   30 STEPS_READ  31 STEPS_WRITE               10-byte step records; the playing pattern, or with a pattern byte any (0x1000000)
 *   33 PATTERN_SELECT  34 PATTERN_INFO
 *   38 SONG_READ  39 SONG_WRITE                 the arrangement's blocks and loops, 80 bytes (pattern_song.h)
 *   3A BLOCK_READ 3B BLOCK_WRITE                a block's mutes, fill span, SONG A and SONG B
 *   44 MODES                                    what a button combination sets on the panel: polyphony, Chord mode
 *   50 PROJECT_INFO  51 PROJECT_LOAD  52 PROJECT_SAVE   the loaded slot; load a slot; save to a slot (capability 0x100000)
 *   53 SILENCE                                  ends every note and effect tail while stopped, as SAVE does first (capability 0x4000000)
 *   75 KNOB_GET_MANY  76 KNOB_SET_MANY          many knobs in one exchange (capability 0x200000)
 *   36 STEPS_SPARSE                             every step that is on, in lanes chosen, streamed as several replies (0x400000)
 *   45 ENGINE  46 ENGINE_SET                    a track's engine, by its place in the list of engines the track takes (capability 0x2000000)
 *   47 DRUM_VOICE  48 DRUM_VOICE_SET            the sound a drum lane plays, one of three for each lane
 *   60 SESSION_READ                             the whole session record in 112-byte parts (capability 0x100)
 * Speed (28 Nov 2026): a request is released before its reply is sent, so the client's next request is never
 * refused because the last one still holds the receive buffer; a reply with no room in the USB queue is kept and
 * sent when room comes; PING counts requests that arrived while the buffer was full and replies that were lost. */
#ifndef BR_INSTRUMENT_JCP_H
#define BR_INSTRUMENT_JCP_H

enum { JCP_OK, JCP_UNKNOWN_COMMAND, JCP_BAD_LENGTH, JCP_BAD_ARGUMENT, JCP_NO_SESSION, JCP_NOT_CONTROLLER,
       JCP_BUSY, JCP_PLAYER_ACTIVE, JCP_NOT_ALLOWED, JCP_NOT_AVAILABLE, JCP_UNSUPPORTED, JCP_FULL };
#define JCP_BODY_MAX 120u
#define JCP_STEP_BYTES 10u
#define JCP_SESSION_FORMAT BR_V17_VERSION        /* the current session format */

#if defined(DINGHY_HOST) || defined(DINGHY_WEB)
static uint8_t jcp_in[520];                     /* a decoded request */
static uint8_t jcp_out[8u + JCP_BODY_MAX];      /* a decoded reply */
static uint8_t jcp_wire_buf[6u + 152u];
#else
/* On the instrument JCP borrows the updater's three buffers (ota.c): both run in the foreground and never at
 * the same time, and static RAM is short (the SMK-37 Pro has under 2 KB to spare). */
#define jcp_in ota_dec                          /* 640 B: a decoded request */
#define jcp_out ota_msg                         /* 136 B: a decoded reply (127 used) */
#define jcp_wire_buf ota_wire                   /* 162 B: the reply on the wire (151 used) */
_Static_assert(sizeof ota_msg >= 7u + JCP_BODY_MAX && sizeof ota_wire >= 5u + ((7u + JCP_BODY_MAX) * 8u + 6u) / 7u, "JCP reply fits the updater's buffers");
#endif
static struct { uint32_t heard; uint16_t changes; uint8_t on, notices; } br_jcp;

#if defined(DINGHY_HOST) || defined(DINGHY_WEB)
static uint8_t jcp_host_out[512];               /* the last frame sent, for tests */
static uint32_t jcp_host_len;
static int jcp_wire(const uint8_t *p, uint32_t n)
{ if (n > sizeof jcp_host_out) return -1; memcpy(jcp_host_out, p, n); jcp_host_len = n; return 0; }
static uint8_t jcp_host_notice[8][160];         /* notices sent and not yet taken, oldest first */
static uint8_t jcp_host_notice_len[8];
static uint32_t jcp_host_notice_w, jcp_host_notice_r;
static int jcp_notice_wire(const uint8_t *p, uint32_t n)
{
    if (n > sizeof jcp_host_notice[0] || jcp_host_notice_w - jcp_host_notice_r >= 8u) return -1;
    memcpy(jcp_host_notice[jcp_host_notice_w & 7u], p, n); jcp_host_notice_len[jcp_host_notice_w++ & 7u] = (uint8_t)n;
    return 0;
}
static uint32_t jcp_host_notice_take(const uint8_t **p)      /* the oldest notice and its length; 0: none */
{
    uint32_t n;
    if (jcp_host_notice_r == jcp_host_notice_w) return 0u;
    *p = jcp_host_notice[jcp_host_notice_r & 7u]; n = jcp_host_notice_len[jcp_host_notice_r++ & 7u];
    return n;
}
static uint32_t jcp_room(uint32_t n) { (void)n; return 1u; }
/* On the host a streamed part goes into the notice queue (the page or test takes it from there). */
static uint32_t jcp_stream_room(void) { return jcp_host_notice_w - jcp_host_notice_r < 8u; }
#define jcp_stream_wire(p, n) ((void)jcp_notice_wire(p, n))
#if defined(BR_DIAGNOSTIC_TEST)
static uint32_t br_jcp_session_part(uint32_t offset, uint32_t count, uint8_t *out);   /* instrument_diagnostic.c */
#else
static br_session_t jcp_session_copy;           /* SESSION_READ's snapshot (the instrument uses the diagnostic one) */
static uint32_t br_jcp_session_part(uint32_t offset, uint32_t count, uint8_t *out)
{
    if (!count || offset >= sizeof(br_session_t) || count > sizeof(br_session_t) - offset) return 0u;
    if (!offset && !br_capture(&jcp_session_copy)) return 0u;
    memcpy(out, (const uint8_t *)&jcp_session_copy + offset, count);
    return count;
}
#endif
#define jcp_release() ((void)0)
#define jcp_dropped_requests() 0u
#else
static uint32_t jcp_room(uint32_t n)                    /* the USB SysEx queue can take a wire message of n bytes */
{
    return usb.config && !usb.suspended && SXQ - (so_w - so_r) >= (n + 2u) / 3u + 1u;
}
static int jcp_wire(const uint8_t *p, uint32_t n)       /* never waits: no room, not sent (kept, see jcp_pending) */
{
    if (!jcp_room(n)) return -1;
    return ota_wire_send(p, n);
}
#define jcp_notice_wire jcp_wire
static void ota_frame_done(void);
static uint32_t usb_sx_dropped(void);
/* The request is decoded into jcp_in before it is handled: the receive buffer is free from then on, so the next
 * request can arrive while this one is answered (before, a reply could reach the host and the host's next request
 * arrive before the main loop released the buffer, and that request was dropped: about 2 % of requests). */
#define jcp_release() ota_frame_done()
#define jcp_dropped_requests() usb_sx_dropped()
#define jcp_stream_room() jcp_room(5u + ((7u + JCP_BODY_MAX) * 8u + 6u) / 7u)
#define jcp_stream_wire(p, n) ((void)(p), (void)(n))   /* jcp_reply has sent it (never put work in these arguments) */
static uint32_t br_jcp_session_part(uint32_t offset, uint32_t count, uint8_t *out);   /* instrument_diagnostic.c */
#endif
/* Speed bookkeeping: a reply the USB queue had no room for is kept and sent when room comes (it is not dropped);
 * a streamed reply sends its next part when room comes. */
static struct { uint32_t since; uint16_t pending, unsent; } jcp_tx;
static struct { uint32_t since; uint8_t on, head, seq, mask, lane, step, part, pattern; } jcp_stream;   /* pattern: 255 the playing one */

static uint32_t jcp_pack7(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t acc = 0u, bits = 0u, o = 0u;
    while (n--) { acc |= (uint32_t)*in++ << bits; bits += 8u; while (bits >= 7u) { out[o++] = (uint8_t)(acc & 0x7Fu); acc >>= 7; bits -= 7u; } }
    if (bits) out[o++] = (uint8_t)(acc & 0x7Fu);
    return o;
}
static uint32_t jcp_unpack7(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t max)
{
    uint32_t acc = 0u, bits = 0u, o = 0u;
    while (n--) { acc |= (uint32_t)(*in++ & 0x7Fu) << bits; bits += 7u; if (bits >= 8u) { if (o < max) out[o] = (uint8_t)acc; ++o; acc >>= 8; bits -= 8u; } }
    return o;
}
static void jcp_w32(uint8_t *p, int32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int32_t jcp_r32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }
static uint32_t jcp_text(uint8_t *out, uint32_t at, const char *s)     /* a zero-ended string, cut to fit */
{
    while (s && *s && at + 1u < JCP_BODY_MAX) out[at++] = (uint8_t)*s++;
    out[at++] = 0u;
    return at;
}

static uint32_t jcp_reply(uint32_t head, uint32_t seq, uint32_t cmd, uint32_t n)   /* the body is at jcp_out + 6; the wire length */
{
    uint32_t i, sum = 0u, w;
    jcp_out[0] = 1u; jcp_out[1] = (uint8_t)(1u | (head & 0xFCu)); jcp_out[2] = (uint8_t)seq; jcp_out[3] = (uint8_t)cmd;
    jcp_out[4] = (uint8_t)n; jcp_out[5] = (uint8_t)(n >> 8);
    for (i = 0u; i < 6u + n; ++i) sum += jcp_out[i];
    jcp_out[6u + n] = (uint8_t)~sum;
    jcp_wire_buf[0] = 0xF0u; jcp_wire_buf[1] = 0x7Du; jcp_wire_buf[2] = 0x4Au; jcp_wire_buf[3] = 0x43u;
    w = 4u + jcp_pack7(jcp_out, 7u + n, jcp_wire_buf + 4u);
    jcp_wire_buf[w++] = 0xF7u;
    jcp_tx.pending = 0u;
    if (jcp_wire(jcp_wire_buf, w)) { jcp_tx.pending = (uint16_t)w; jcp_tx.since = fm1_ms; }   /* sent when room comes */
    return w;
}
/* A kept reply, from the foreground loop: sent when the queue has room; given up after 200 ms (the client has
 * asked again by then). 1: a reply is still waiting, nothing else may use the wire buffer. */
static uint32_t jcp_flush(void)
{
    if (!jcp_tx.pending) return 0u;
    if (!jcp_wire(jcp_wire_buf, jcp_tx.pending)) { jcp_tx.pending = 0u; return 0u; }
    if ((uint32_t)(fm1_ms - jcp_tx.since) > 200u) { jcp_tx.pending = 0u; if (jcp_tx.unsent < 0xFFFFu) ++jcp_tx.unsent; return 0u; }
    return 1u;
}

/* ---- the panel's knob code, reached without moving the panel ---- */
typedef struct { uint32_t page, part, lane, cursor, step_bank, gate_bank, edit_key, edit_time, screen, redraw; } jcp_saved_t;

static uint32_t jcp_place_ok(uint32_t part, uint32_t lane, uint32_t page, uint32_t screen, uint32_t knob)
{
    uint32_t count, old = br_ui.page;
    if (part >= BR_PARTS || lane >= BR_DRUM_LANES || page >= BR_PAGE_COUNT || knob >= 4u) return 0u;
#ifdef BR_PATTERN_SONG
    if (page == BR_PAGE_PS) return 0u;          /* the arrangement has its own commands */
#endif
    if (page == BR_PAGE_SCALE) return 0u;       /* the sound browser loads sounds as it moves */
    br_ui.page = page; count = br_screen_count(); br_ui.page = old;
    if (screen >= count) return 0u;
    if (page == BR_PAGE_ROUTE && screen == 2u) return 0u;      /* counted, but not a screen */
    return 1u;
}
static void jcp_enter(jcp_saved_t *s, uint32_t part, uint32_t lane, uint32_t page, uint32_t screen)
{
    s->page = br_ui.page; s->part = br_ui.part; s->lane = br_ui.lane; s->cursor = br_ui.cursor;
    s->step_bank = br_ui.step_bank; s->gate_bank = br_ui.gate_bank;
    s->edit_key = br_ui.edit_key; s->edit_time = br_ui.edit_time; s->redraw = br_ui.redraw;
    s->screen = br_ui.screen[page];
    br_ui.page = page; br_ui.screen[page] = screen; br_ui.part = part; br_ui.lane = lane;
}
static void jcp_leave(const jcp_saved_t *s, uint32_t page, uint32_t changed)
{
    uint32_t length;
    br_ui.screen[page] = s->screen;
    br_ui.page = s->page; br_ui.part = s->part; br_ui.lane = s->lane;
    br_ui.gate_bank = s->gate_bank; br_ui.edit_key = s->edit_key; br_ui.edit_time = s->edit_time;
    length = br_part[br_ui.part].length;        /* a shorter pattern pulls the shown track's cursor in, as the knob does */
    br_ui.cursor = length && s->cursor >= length ? length - 1u : s->cursor;
    br_ui.step_bank = br_ui.cursor / BR_BANK_STEPS;
    br_ui.redraw = changed ? 1u : s->redraw;
}
static uint32_t jcp_hands_on(void)              /* the player is editing by hand: remote changes wait */
{
    if (br_step_press_pending() || br_seq_step_edit()) return 1u;
#if defined(FM1_DEVICE) || defined(DINGHY_DEVICE_SAVE_TEST)
    if (es.mode) return 1u;                     /* the SAVE menu */
#endif
    return 0u;
}

/* ---- steps of the playing pattern ---- */
static void jcp_step_read(uint32_t part, uint32_t lane, uint32_t step, uint8_t *r)
{
    uint32_t word = br_part[part].step[step], length = br_step_length_get(part, step, lane);
    memset(r, 0, JCP_STEP_BYTES);
    if (part == BR_DRUM_PART) {
        r[0] = (uint8_t)((BR_STEP_HIT(word) >> lane & 1u) | (BR_STEP_ACC(word) >> lane & 1u) << 2);
        r[7] = br_seq_kit_retrig[step][lane];   /* bits 6-7: the step's own sound */
    } else {
        r[0] = (uint8_t)(((word & BR_STEP_ON) ? 1u : 0u) | ((word & BR_STEP_TIE) ? 2u : 0u));
        if (word & BR_STEP_ON) { r[7] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 0u); r[8] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 1u); r[9] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 2u); }
    }
    r[1] = (uint8_t)br_step_note_get(part, step, lane);
    r[2] = (uint8_t)br_step_velocity_get(part, step, lane);
    r[3] = (uint8_t)length; r[4] = (uint8_t)(length >> 8);
    r[5] = (uint8_t)br_step_condition_get(part, step, lane);
    r[6] = (uint8_t)br_step_micro_get(part, step, lane);
}
static uint32_t jcp_step_write(uint32_t part, uint32_t lane, uint32_t step, const uint8_t *r)
{
    uint32_t on = r[0] & 1u, note = r[1], velocity = r[2], length = (uint32_t)r[3] | (uint32_t)r[4] << 8;
    int32_t minimum, maximum, micro = (int8_t)r[6];
    if (note > 127u || velocity > 127u || length > BR_STEP_LENGTH_MAX || r[5] >= BR_STEP_COND_COUNT) return JCP_BAD_ARGUMENT;
    if (!on) { br_step_trigger_clear(part, step, lane); return JCP_OK; }
    if (!velocity) velocity = 100u;
    if (part == BR_DRUM_PART) {
        uint32_t word = br_part[part].step[step];
        word |= 1u << lane;
        word = (r[0] & 4u) ? word | (1u << (lane + 8u)) : word & ~(1u << (lane + 8u));
        br_part[part].step[step] = word;
        br_seq_kit_retrig[step][lane] = r[7];
    } else {
        uint32_t word = BR_NOTE_STEP(note, velocity) | ((r[0] & 2u) ? BR_STEP_TIE : 0u);
        if (r[7] > 31u || r[8] > 31u || r[9] > 31u) return JCP_BAD_ARGUMENT;
        word |= (uint32_t)r[7] | (uint32_t)r[8] << 5 | (uint32_t)r[9] << 10;
        if (!br_chord_word_valid(word)) return JCP_BAD_ARGUMENT;
        br_part[part].step[step] = word;
        if (!length) length = BR_STEP_LENGTH_DEFAULT;
    }
    br_step_note_set(part, step, lane, note);
    br_step_velocity_set(part, step, lane, velocity);
    br_step_length_set(part, step, lane, length);
    br_step_condition_set(part, step, lane, r[5]);
    br_micro_bounds(part, step, &minimum, &maximum);
    br_step_micro_set(part, step, lane, micro < minimum ? minimum : micro > maximum ? maximum : micro);
    return JCP_OK;
}

/* ---- steps of a pattern that is not playing (capability 0x1000000) ----
 * The other patterns are kept compressed in the pattern store. One is decoded into the store's staging snapshot
 * (pattern_owner.c: br_ps_stored_open), read or changed there with the two functions below, which do to a
 * snapshot what jcp_step_read and jcp_step_write do to the live fields, and for a change encoded back. The live
 * fields are not written: the playing pattern goes on undisturbed. */
#if defined(BR_PATTERN_SONG) && defined(BR_PATTERN_OWNER_HOST) && BR_PATTERN_OWNER_HOST
#define JCP_STORED 1
#include "pattern_stored.h"
static void jcp_stored_step_read(const br_pattern_snapshot *s, uint32_t part, uint32_t lane, uint32_t step, uint8_t *r)
{
    uint32_t word = s->step[part][step], length;
    memset(r, 0, JCP_STEP_BYTES);
    if (part == BR_DRUM_PART) {
        uint32_t pitch = s->kit_pitch[step][lane];
        r[0] = (uint8_t)((BR_STEP_HIT(word) >> lane & 1u) | (BR_STEP_ACC(word) >> lane & 1u) << 2);
        r[1] = (uint8_t)(pitch >= 36u && pitch <= 84u ? pitch : BR_STEP_PITCH_DEFAULT);
        r[2] = s->kit_velocity[step][lane];
        length = s->kit_length[step][lane];
        r[5] = s->kit_condition[step][lane]; r[6] = (uint8_t)s->kit_micro[step][lane];
        r[7] = s->kit_retrig[step][lane];
    } else {
        r[0] = (uint8_t)(((word & BR_STEP_ON) ? 1u : 0u) | ((word & BR_STEP_TIE) ? 2u : 0u));
        if (word & BR_STEP_ON) {
            r[1] = (uint8_t)BR_STEP_NOTE(word); r[2] = (uint8_t)BR_STEP_VEL(word);
            r[7] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 0u); r[8] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 1u); r[9] = (uint8_t)BR_STEP_CHORD_OFFSET(word, 2u);
        } else {
            r[1] = (uint8_t)(s->synth_note[part][step] < 128u ? s->synth_note[part][step] : 60u);
            r[2] = (uint8_t)(s->synth_velocity[part][step] < 128u ? s->synth_velocity[part][step] : 100u);
        }
        length = s->synth_length[part][step] ? s->synth_length[part][step] : BR_STEP_LENGTH_DEFAULT;
        r[5] = s->synth_condition[part][step]; r[6] = (uint8_t)s->synth_micro[part][step];
    }
    r[3] = (uint8_t)length; r[4] = (uint8_t)(length >> 8);
}
static uint32_t jcp_stored_step_write(br_pattern_snapshot *s, uint32_t part, uint32_t lane, uint32_t step, const uint8_t *r)
{
    uint32_t on = r[0] & 1u, note = r[1], velocity = r[2], length = (uint32_t)r[3] | (uint32_t)r[4] << 8;
    int32_t minimum, maximum, micro = (int8_t)r[6];
    if (note > 127u || velocity > 127u || length > BR_STEP_LENGTH_MAX || r[5] >= BR_STEP_COND_COUNT) return JCP_BAD_ARGUMENT;
    if (!velocity) velocity = 100u;
    br_micro_bounds_of(s->division[part], s->length[part], step, &minimum, &maximum);
    micro = micro < minimum ? minimum : micro > maximum ? maximum : micro;
    if (part == BR_DRUM_PART) {
        uint32_t word = s->step[part][step] & ~((1u << lane) | (1u << (lane + 8u)));
        if (!on) {                                  /* as br_step_trigger_clear leaves a drum step */
            s->step[part][step] = word;
            s->kit_retrig[step][lane] = 0u; s->kit_pitch[step][lane] = 255u; s->kit_micro[step][lane] = 0;
            s->kit_velocity[step][lane] = 100u;
            s->kit_length[step][lane] = 0u; s->kit_condition[step][lane] = BR_STEP_COND_ALWAYS;
            return JCP_OK;
        }
        s->step[part][step] = word | 1u << lane | ((r[0] & 4u) ? 1u << (lane + 8u) : 0u);
        s->kit_retrig[step][lane] = r[7];
        s->kit_pitch[step][lane] = (uint8_t)(note < 36u ? 36u : note > 84u ? 84u : note);
        s->kit_velocity[step][lane] = (uint8_t)velocity;
        s->kit_length[step][lane] = (uint16_t)length;
        s->kit_condition[step][lane] = r[5]; s->kit_micro[step][lane] = (int8_t)micro;
    } else {
        uint32_t word = BR_NOTE_STEP(note, velocity) | ((r[0] & 2u) ? BR_STEP_TIE : 0u);
        if (!on) {                                  /* as br_step_trigger_clear leaves a synth step */
            s->step[part][step] = 0u;
            s->synth_note[part][step] = 255u; s->synth_micro[part][step] = 0; s->synth_velocity[part][step] = 255u;
            s->synth_length[part][step] = 0u; s->synth_condition[part][step] = BR_STEP_COND_ALWAYS;
            return JCP_OK;
        }
        if (r[7] > 31u || r[8] > 31u || r[9] > 31u) return JCP_BAD_ARGUMENT;
        word |= (uint32_t)r[7] | (uint32_t)r[8] << 5 | (uint32_t)r[9] << 10;
        if (!br_chord_word_valid(word)) return JCP_BAD_ARGUMENT;
        s->step[part][step] = word;
        s->synth_velocity[part][step] = (uint8_t)velocity;
        s->synth_length[part][step] = (uint16_t)(length ? length : BR_STEP_LENGTH_DEFAULT);
        s->synth_condition[part][step] = r[5]; s->synth_micro[part][step] = (int8_t)micro;
    }
    return JCP_OK;
}
/* The pattern a request names: 255 or the active one is the live fields (*s is 0); another is opened from the
 * store (close it with jcp_pattern_close). A result other than OK: nothing is open. */
static uint32_t jcp_pattern_open(uint32_t pattern, int create, br_pattern_snapshot **s)
{
    int r;
    *s = 0;
    if (pattern == 255u || (pattern == br_ps_state.active && br_ps_state.queued == FM1_PATTERN_NONE)) return JCP_OK;
    if (pattern >= FM1_PATTERN_COUNT) return JCP_BAD_ARGUMENT;
    r = br_ps_stored_open(pattern, create, s);
    if (r != BR_PS_STORED_OK) *s = 0;
    return r == BR_PS_STORED_OK ? JCP_OK : r == BR_PS_STORED_UNUSED ? JCP_NOT_AVAILABLE : r == BR_PS_STORED_BUSY ? JCP_BUSY : JCP_NOT_ALLOWED;
}
static void jcp_pattern_close(const br_pattern_snapshot *s) { if (s) br_ps_stored_close(); }
#else
#define JCP_STORED 0
#endif
#if JCP_STORED
#define JCP_SNAPSHOT br_pattern_snapshot
#define jcp_step_get(s, part, lane, step, r) ((s) ? jcp_stored_step_read(s, part, lane, step, r) : jcp_step_read(part, lane, step, r))
#else
#define JCP_SNAPSHOT void
#define jcp_step_get(s, part, lane, step, r) jcp_step_read(part, lane, step, r)
#endif

/* ---- STEPS_SPARSE: every step that is on, lane by lane (0..2 synth tracks, 3..6 drum lanes), as many replies of
 * the same sequence number as it takes. Body of a part: result, flags (bit 0: more parts follow), part number,
 * then entries of lane, step and the 10-byte step record, nine to a part. ---- */
#define JCP_SPARSE_LANES (BR_SYNTH_PARTS + BR_DRUM_LANES)
static uint32_t jcp_sparse_fill(uint8_t *o, uint32_t part_no)    /* one part from jcp_stream's place; moves it on */
{
    uint32_t n = 3u, k, s, part, lane;
    uint8_t r[JCP_STEP_BYTES];
    JCP_SNAPSHOT *from = 0;                     /* 0: the live fields */
#if JCP_STORED
    /* A stored pattern is decoded again for each part: the staging snapshot is not kept between passes of the
     * main loop. If it cannot be had now (a switch is queued), the stream ends with that result. */
    o[0] = (uint8_t)jcp_pattern_open(jcp_stream.pattern, 0, &from);
    if (o[0] != JCP_OK) { jcp_stream.on = 0u; return 1u; }
#endif
    o[0] = JCP_OK; o[1] = 0u; o[2] = (uint8_t)part_no;
    for (k = jcp_stream.lane; k < JCP_SPARSE_LANES; ++k, jcp_stream.step = 0u) {
        if (!(jcp_stream.mask >> k & 1u)) continue;
        part = k < BR_SYNTH_PARTS ? k : BR_DRUM_PART; lane = k < BR_SYNTH_PARTS ? 0u : k - BR_SYNTH_PARTS;
        for (s = jcp_stream.step; s < BR_STEPS; ++s) {
            jcp_step_get(from, part, lane, s, r);
            if (!(r[0] & 1u)) continue;
            if (n + 2u + JCP_STEP_BYTES > JCP_BODY_MAX) { jcp_stream.lane = (uint8_t)k; jcp_stream.step = (uint8_t)s; o[1] = 1u; goto done; }
            o[n++] = (uint8_t)k; o[n++] = (uint8_t)s; memcpy(o + n, r, JCP_STEP_BYTES); n += JCP_STEP_BYTES;
        }
    }
    jcp_stream.on = 0u;
done:
#if JCP_STORED
    jcp_pattern_close(from);
#endif
    return n;
}
static void jcp_stream_next(void)               /* the next part, when the queue has room for the largest reply */
{
    if ((uint32_t)(fm1_ms - jcp_stream.since) > 2000u) { jcp_stream.on = 0u; return; }
    if (!jcp_stream_room()) return;
    jcp_stream.since = fm1_ms;
    {   /* built and sent here; on the host the part is also handed to the notice queue (jcp_stream_wire) */
        uint32_t w = jcp_reply(jcp_stream.head, jcp_stream.seq, 0x36u, jcp_sparse_fill(jcp_out + 6u, ++jcp_stream.part));
        jcp_stream_wire(jcp_wire_buf, w);
    }
}

/* ---- many knobs in one exchange: one item of KNOB_GET_MANY / KNOB_SET_MANY at o + n: result, then (when the knob
 * answered) its value s32 and, with flag 0 of the request, its text up to 24 characters. ---- */
#define JCP_ITEM_TEXT 24u
static uint32_t jcp_knob_item(const uint8_t *a, uint32_t set, int32_t want, uint32_t with_text, uint8_t *o, uint32_t n)
{
    jcp_saved_t s; br_control_t c; char text[32];
    uint32_t part = a[0], lane = a[1], page = a[2], screen = a[3], knob = a[4], changed = 0u, i;
    uint8_t result = JCP_OK;
    if (!jcp_place_ok(part, lane, page, screen, knob)) { o[n++] = JCP_BAD_ARGUMENT; return n; }
    jcp_enter(&s, part, lane, page, screen);
    c = br_control(knob);
    if (!c.label || !c.label[0]) result = JCP_NOT_AVAILABLE;
    else if (set) {
        want = br_clip(want, c.low, c.high);
        if (want != c.value) { br_control_turn(knob, want - c.value); c = br_control(knob); changed = 1u; }
        if (c.value != want) result = JCP_NOT_ALLOWED;
    }
    text[0] = 0;
    if (result != JCP_NOT_AVAILABLE && with_text) { if (c.text) br_text_copy(text, c.text, sizeof text); else br_control_text(knob, &c, text); }
    jcp_leave(&s, page, changed);
    o[n++] = result;
    if (result == JCP_NOT_AVAILABLE) return n;
    jcp_w32(o + n, c.value); n += 4u;
    if (with_text) { for (i = 0u; text[i] && i < JCP_ITEM_TEXT; ++i) o[n++] = (uint8_t)text[i]; o[n++] = 0u; }
    return n;
}

static uint16_t jcp_changes(void);
static uint32_t jcp_state(uint8_t *o)           /* the body of STATE: result, then 19 bytes */
{
    o[0] = JCP_OK;
    o[1] = (uint8_t)br_playing; o[2] = (uint8_t)br_recording; o[3] = (uint8_t)br_ui.cursor;
#ifdef BR_PATTERN_SONG
    o[4] = br_ps_state.active; o[5] = br_ps_state.queued; o[6] = br_ps_state.song_position; o[11] = (uint8_t)br_ps_state.song_enabled;
#else
    o[4] = 0u; o[5] = 255u; o[6] = 0u; o[11] = 0u;
#endif
    o[7] = (uint8_t)br_ui.part; o[8] = (uint8_t)br_ui.page; o[9] = (uint8_t)br_ui.screen[br_ui.page];
    o[10] = (uint8_t)br_midi_clock_active;
    /* since capability 0x2000: where each track's sequence is, the lane shown, a hand on the panel, the tempo */
    { uint32_t p; for (p = 0u; p < 4u; ++p) o[12u + p] = p < BR_PARTS ? (uint8_t)br_step_pos[p] : 0u; }
    o[16] = (uint8_t)br_ui.lane; o[17] = (uint8_t)jcp_hands_on();
    o[18] = (uint8_t)br_bpm; o[19] = (uint8_t)(br_bpm >> 8);
    return 20u;
}
static uint32_t jcp_mixer(uint8_t *o)           /* the body of MIXER: result, track mutes, track solos, drum mutes, drum solos */
{
    uint32_t p, lanes = (1u << BR_DRUM_LANES) - 1u;
    o[0] = JCP_OK; o[1] = 0u;
    for (p = 0u; p < BR_PARTS; ++p) o[1] |= (uint8_t)((br_part[p].sound.mute ? 1u : 0u) << p);
    o[2] = (uint8_t)br_solo_mask; o[3] = (uint8_t)(br_kit_mute_mask & lanes); o[4] = (uint8_t)(br_kit_solo_mask & lanes);
    return 5u;
}
/* The body of MODES: result, polyphony on (a bit for each synth track), the tracks that have that switch, Chord
 * mode (0 off, 1 on, 2 this product has none). */
static uint32_t jcp_modes(uint8_t *o)
{
    o[0] = JCP_OK; o[1] = 0u; o[2] = 0u;
#if BR_POLY_UI
    for (uint32_t p = 0u; p < BR_SYNTH_PARTS; ++p) {
        o[2] |= (uint8_t)(1u << p);
        if (br_part[p].sound.voice_mode == 2u || (br_part[p].sound.voice_mode == 0u && !br_poly_user_off)) o[1] |= (uint8_t)(1u << p);
    }
#endif
#if BR_PRODUCT_SMK37
    o[3] = br_smk_chord_on ? 1u : 0u;
#else
    o[3] = 2u;
#endif
    return 4u;
}

/* ---- notices: what changes on the unit, told to a client that asked for them in HELLO (frames of kind 2) ----
 * A knob a hand turned (its place and new value), a lane whose steps changed, the panel, the transport and the
 * pattern (STATE), the mutes and solos, the arrangement. Anything else that moves the change counter is told as
 * OTHER, and the client reads the unit again. Changes the client asked for itself are not told back.
 * Notices stop when the client has been silent for four seconds, and an updater frame ends them until the next HELLO. */
#define JCP_LANES (BR_SYNTH_PARTS + BR_DRUM_LANES)
static struct {
    uint32_t next_ms, state_ms, lane_hash[JCP_LANES];
    uint16_t edits, seq, song, used;
    uint8_t state[20], mix[5], modes[4];
    uint8_t lane, rehash, wait, primed;
} jcp_watch;

static int jcp_notice(uint32_t cmd, uint32_t n)         /* the body is at jcp_out + 6; 0: sent */
{
    uint32_t i, sum = 0u, w;
    jcp_out[0] = 1u; jcp_out[1] = 2u; jcp_out[2] = (uint8_t)jcp_watch.seq; jcp_out[3] = (uint8_t)cmd;
    jcp_out[4] = (uint8_t)n; jcp_out[5] = (uint8_t)(n >> 8);
    for (i = 0u; i < 6u + n; ++i) sum += jcp_out[i];
    jcp_out[6u + n] = (uint8_t)~sum;
    jcp_wire_buf[0] = 0xF0u; jcp_wire_buf[1] = 0x7Du; jcp_wire_buf[2] = 0x4Au; jcp_wire_buf[3] = 0x43u;
    w = 4u + jcp_pack7(jcp_out, 7u + n, jcp_wire_buf + 4u);
    jcp_wire_buf[w++] = 0xF7u;
    if (jcp_notice_wire(jcp_wire_buf, w)) return -1;
    ++jcp_watch.seq;
    /* STATE, SONG and PATTERN_INFO also move during playback. They cannot account for
     * a pending sound edit. Only notices that describe edits can replace OTHER. */
    if (cmd == 0x71u || cmd == 0x43u || cmd == 0x44u || cmd == 0x30u) jcp_watch.wait = 0u;
    return 0;
}
static uint32_t jcp_lane_hash(uint32_t k)       /* the steps a lane plays, and how many */
{
    uint32_t part = k < BR_SYNTH_PARTS ? k : BR_DRUM_PART, lane = k < BR_SYNTH_PARTS ? 0u : k - BR_SYNTH_PARTS;
    uint32_t h = 2166136261u, s, i, length = br_part[part].length;
    uint8_t r[JCP_STEP_BYTES];
    if (length > BR_STEPS) length = BR_STEPS;
    for (s = 0u; s < length; ++s) {
        jcp_step_read(part, lane, s, r);
        if (!(r[0] & 1u)) { h = (h ^ 0x55u) * 16777619u; continue; }       /* an empty step: only that it is empty */
        for (i = 0u; i < JCP_STEP_BYTES; ++i) h = (h ^ r[i]) * 16777619u;
    }
    return h ^ length;
}
static uint16_t jcp_song_mark(void)
{
#ifdef BR_PATTERN_SONG
    return (uint16_t)br_ps_state.changes;
#else
    return 0u;
#endif
}
static uint16_t jcp_used_mark(void)
{
#ifdef BR_PATTERN_SONG
    return (uint16_t)br_ps_state.used;
#else
    return 1u;
#endif
}
/* Watch edits independently of transport, tempo and song position. In particular a
 * bar can coincide with a CC or OCT- + SAVE. PING and OTHER still include both. */
static uint32_t jcp_edit_sum(void)
{
    uint32_t p, sum = br_master.revision + br_swing;
    for (p = 0u; p < BR_PARTS; ++p) sum += br_part[p].revision * (p + 3u);
    return sum;
}
static uint16_t jcp_edit_mark(void) { uint32_t sum = jcp_edit_sum(); return (uint16_t)(sum ^ sum >> 16); }
/* What the client just did itself is not news: take it as the new mark. */
static void jcp_watch_rebase(uint32_t cmd, const uint8_t *b, uint32_t n)
{
    uint8_t mix[5];
    jcp_watch.edits = jcp_edit_mark();
    (void)jcp_mixer(mix); memcpy(jcp_watch.mix, mix, sizeof mix);
    (void)jcp_modes(mix); memcpy(jcp_watch.modes, mix, sizeof jcp_watch.modes);
    jcp_watch.song = jcp_song_mark(); jcp_watch.used = jcp_used_mark();
    if (cmd == 0x31u && n >= 2u && b[0] < BR_PARTS) {
        uint32_t k = b[0] == BR_DRUM_PART ? BR_SYNTH_PARTS + (b[1] < BR_DRUM_LANES ? b[1] : 0u) : b[0];
        if (k < JCP_LANES) jcp_watch.lane_hash[k] = jcp_lane_hash(k);
    }
    if (cmd == 0x71u || cmd == 0x76u) jcp_watch.rehash = JCP_LANES;      /* a setting can change what a track plays (its length) */
}
static void br_jcp_quiet(void) { br_jcp.notices = 0u; jcp_tx.pending = 0u; jcp_stream.on = 0u; }   /* the updater writes the wire buffer */
/* Called from the foreground, often. Looks at one thing at a time, so that it costs little. */
static void br_jcp_watch(void)
{
    uint8_t *o = jcp_out + 6u, now[20];
    uint32_t k, n;
    uint16_t edits;
    if (jcp_flush()) return;                     /* a kept reply goes first; nothing else may use the wire buffer */
    if (jcp_stream.on) { jcp_stream_next(); return; }
    if (!br_jcp.notices) { jcp_watch.primed = 0u; return; }
    if ((uint32_t)(fm1_ms - br_jcp.heard) > 4000u) { br_jcp.notices = 0u; jcp_watch.primed = 0u; return; }
    if ((int32_t)(fm1_ms - jcp_watch.next_ms) < 0) return;
    jcp_watch.next_ms = fm1_ms + 25u;
    if (!jcp_watch.primed) {                    /* a new listener: what is there now is the mark */
        for (k = 0u; k < JCP_LANES; ++k) jcp_watch.lane_hash[k] = jcp_lane_hash(k);
        (void)jcp_state(jcp_watch.state); (void)jcp_mixer(jcp_watch.mix); (void)jcp_modes(jcp_watch.modes);
        jcp_watch.edits = jcp_edit_mark(); jcp_watch.song = jcp_song_mark(); jcp_watch.used = jcp_used_mark();
        jcp_watch.lane = jcp_watch.rehash = jcp_watch.wait = 0u; jcp_watch.state_ms = fm1_ms;
        br_control_turned = 0u; jcp_watch.primed = 1u;
        return;
    }
    /* Give a specific notice one round of the lanes to explain the counter. Coalesce a sweep of CCs. */
    edits = jcp_edit_mark();
    if (edits != jcp_watch.edits) { jcp_watch.edits = edits; jcp_watch.wait = (uint8_t)(JCP_LANES + 2u); }
    /* knobs a hand turned: the place and the value, as KNOB_SET would be asked. The step knobs are told as steps. */
    if (br_control_turned) {
        uint32_t page = br_ui.page, screen = br_ui.screen[page];
        for (k = 0u; k < 4u; ++k) if (br_control_turned & (1u << k)) {
            br_control_t c;
            char text[32];
            if (!jcp_place_ok(br_ui.part, br_ui.lane, page, screen, k) || (page == BR_PAGE_SEQ && !screen)) { br_control_turned &= (uint8_t)~(1u << k); continue; }
            c = br_control(k);
            if (!c.label || !c.label[0]) { br_control_turned &= (uint8_t)~(1u << k); continue; }
            o[0] = JCP_OK; o[1] = (uint8_t)br_ui.part; o[2] = (uint8_t)br_ui.lane; o[3] = (uint8_t)page; o[4] = (uint8_t)screen; o[5] = (uint8_t)k;
            jcp_w32(o + 6u, c.value);
            text[0] = 0;
            if (c.text) n = jcp_text(o, 10u, c.text); else { br_control_text(k, &c, text); n = jcp_text(o, 10u, text); }
            if (jcp_notice(0x71u, n)) return;                       /* no room: try again next time */
            br_control_turned &= (uint8_t)~(1u << k);
            if (page == BR_PAGE_SEQ) jcp_watch.rehash = JCP_LANES; /* a track's length: its lanes are read again */
        }
    }
    /* Show changes immediately. Refresh the playhead up to four times a second. */
    n = jcp_state(now);
    if (memcmp(now, jcp_watch.state, 12u) || memcmp(now + 16u, jcp_watch.state + 16u, 4u) ||
        (br_playing && (uint32_t)(fm1_ms - jcp_watch.state_ms) >= 250u && memcmp(now + 12u, jcp_watch.state + 12u, 4u))) {
        uint32_t pattern = now[4] != jcp_watch.state[4];
        memcpy(o, now, n);
        if (jcp_notice(0x41u, n)) return;
        memcpy(jcp_watch.state, now, sizeof now); jcp_watch.state_ms = fm1_ms;
        if (pattern) jcp_watch.rehash = JCP_LANES;                  /* another pattern: the client reads it anyway */
    }
    n = jcp_mixer(now);
    if (memcmp(now, jcp_watch.mix, n)) { memcpy(o, now, n); if (jcp_notice(0x43u, n)) return; memcpy(jcp_watch.mix, now, n); }
    n = jcp_modes(now);
    if (memcmp(now, jcp_watch.modes, n)) { memcpy(o, now, n); if (jcp_notice(0x44u, n)) return; memcpy(jcp_watch.modes, now, n); }
    if (jcp_song_mark() != jcp_watch.song) { o[0] = JCP_OK; if (jcp_notice(0x39u, 1u)) return; jcp_watch.song = jcp_song_mark(); }
    if (jcp_used_mark() != jcp_watch.used) {
        o[0] = JCP_OK;
#ifdef BR_PATTERN_SONG
        o[1] = br_ps_state.active; o[2] = br_ps_state.queued; o[3] = (uint8_t)br_ps_state.used; o[4] = (uint8_t)(br_ps_state.used >> 8);
#else
        o[1] = 0u; o[2] = 255u; o[3] = 1u; o[4] = 0u;
#endif
        if (jcp_notice(0x34u, 5u)) return;
        jcp_watch.used = jcp_used_mark();
    }
    /* one lane's steps each time */
    k = jcp_watch.lane;
    {
        uint32_t h = jcp_lane_hash(k);
        if (h != jcp_watch.lane_hash[k]) {
            if (!jcp_watch.rehash) {
                o[0] = JCP_OK; o[1] = (uint8_t)(k < BR_SYNTH_PARTS ? k : BR_DRUM_PART); o[2] = (uint8_t)(k < BR_SYNTH_PARTS ? 0u : k - BR_SYNTH_PARTS);
                if (jcp_notice(0x30u, 3u)) return;
            }
            jcp_watch.lane_hash[k] = h;
        }
        if (jcp_watch.rehash) --jcp_watch.rehash;
        jcp_watch.lane = (uint8_t)((k + 1u) % JCP_LANES);
    }
    if (jcp_watch.wait && !--jcp_watch.wait) {
        uint16_t changes = jcp_changes();
        o[0] = JCP_OK; o[1] = (uint8_t)changes; o[2] = (uint8_t)(changes >> 8);
        if (jcp_notice(0x03u, 3u)) jcp_watch.wait = 1u;    /* full send queue, try again next tick */
    }
}

static uint16_t jcp_changes(void)               /* moves whenever a setting, a step or the arrangement changes */
{
    uint32_t sum = jcp_edit_sum() + br_bpm + br_playing * 7u;
#ifdef BR_PATTERN_SONG
    sum += br_ps_state.changes + br_ps_state.active * 11u + br_ps_state.used;
#endif
    return (uint16_t)(sum ^ sum >> 16);
}

#if defined(FM1_DEVICE) || defined(DINGHY_DEVICE_SAVE_TEST)
#define JCP_PROJECTS 1u
/* PROJECT_LOAD, PROJECT_SAVE: what the SAVE menu does for a slot, with its checks and its words when it refuses.
 * The transport must be stopped; sounding notes and effect tails are silenced first, as the menu does on SAVE.
 * Polyphony is left first (the main loop turns it on again afterwards if its conditions still hold).
 * A save without a name keeps the slot's name, or "SLOT nn" for a slot that holds no project.
 * A slot that holds data this firmware cannot read (the menu's USED DATA or OLD FORMAT) is saved over only
 * when the request says so (JCP_SAVE_REPLACE in the slot byte), as the menu asks OVERWRITE? first.
 * Reply: status, the loaded slot + 1 (0 none), then the menu's message when it refused. */
#define JCP_SAVE_REPLACE 0x40u   /* PROJECT_SAVE slot byte: replace a slot whose data cannot be read */
static uint32_t jcp_project(uint32_t save, uint32_t slot, const uint8_t *text, uint32_t tn, uint8_t *o)
{
    static const char alphabet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
    char name[13]; uint32_t i, k, replace = 0u; int ok = 0;
#if BR_FROZEN_SAVE
    if (es_frozen_pending) { o[0] = JCP_BUSY; return 1u; }
#endif
    if (save && (slot & JCP_SAVE_REPLACE)) { replace = 1u; slot &= ~JCP_SAVE_REPLACE; }
    if (slot >= ES_SLOTS || tn > 12u) { o[0] = JCP_BAD_ARGUMENT; return 1u; }
    for (i = 0u; i < tn; ++i) {
        for (k = 0u; alphabet[k] && alphabet[k] != (char)text[i]; ++k) { }
        if (!alphabet[k]) { o[0] = JCP_BAD_ARGUMENT; return 1u; }
    }
    if (jcp_hands_on()) { o[0] = JCP_BUSY; return 1u; }
    if (br_playing) { o[0] = JCP_PLAYER_ACTIVE; return 1u; }
    if (!es_silence_for_save()) { o[0] = JCP_BUSY; return 1u; }
    es.error[0] = 0;
    if (!es_slot_ready((int)slot)) {                                /* the menu reads a slot before it acts on it */
#if BR_PATTERN_PROJECT_UI_TARGET
        if (!es_project_fault && br_pp_target_ready() && es_project_boot_state == 1u) {
            uint32_t recording = br_recording; br_recording = 0u;
            es_scan_slot((int)slot); br_recording = recording;
        }
#else
        if (br_quiescent_transaction_begin()) { es_scan_slot((int)slot); br_quiescent_transaction_end(); }
#endif
    }
    if (!save) {
        if (!es_slot_ready((int)slot)) br_text_copy(es.error, "STORE LOCKED", sizeof es.error);
        else if (!es_slot_loadable((int)slot)) br_text_copy(es.error, "NO PROJECT", sizeof es.error);
        else { es.pending = 1; es.target = (int)slot; es_finish_pending(); es.pending = 0; ok = !es.error[0]; }
    } else if (!replace && es_directory[slot].state == 3) {
        br_text_copy(es.error, es_directory[slot].old ? "OLD FORMAT" : "USED DATA", sizeof es.error);
    } else {
        if (tn) memcpy(name, text, tn);
        else if (es_slot_loadable((int)slot)) { br_text_copy(name, es_directory[slot].name, sizeof name); for (tn = 0u; tn < 12u && name[tn]; ++tn) { } }
        else { memcpy(name, "SLOT 00", 7u); name[5] = (char)('0' + (slot + 1u) / 10u); name[6] = (char)('0' + (slot + 1u) % 10u); tn = 7u; }
        for (i = tn; i < 12u; ++i) name[i] = ' ';
        name[12] = 0;
        ok = es_write((int)slot, name);
        if (ok) br_message("SAVED");
    }
    o[0] = ok ? JCP_OK : JCP_NOT_ALLOWED;
    o[1] = (uint8_t)(es.current + 1);
    i = jcp_text(o, 2u, es.error);
    es.error[0] = 0; br_ui.redraw = 1u;
    return i;
}
#else
#define JCP_PROJECTS 0u
#endif

static void jcp_handle(uint32_t head, uint32_t seq, uint32_t cmd, const uint8_t *b, uint32_t n)
{
    uint8_t *o = jcp_out + 6u;
    uint32_t irq, len = 1u;
    o[0] = JCP_OK;
    jcp_stream.on = 0u; jcp_tx.pending = 0u;
    if (cmd == 0x01u) {                                             /* HELLO: token u16, min, max, flags, name */
        if (n < 5u) { o[0] = JCP_BAD_LENGTH; goto send; }
        br_jcp.on = 1u; br_jcp.notices = (uint8_t)((b[4] >> 1) & 1u); jcp_watch.primed = 0u;
        o[1] = b[0]; o[2] = b[1]; o[3] = 1u; o[4] = 1u;             /* token, client 1, version 1 */
        o[5] = BR_PRODUCT_SMK37 ? 2u : 1u;
        o[6] = (uint8_t)JCP_SESSION_FORMAT; o[7] = 0u;
        jcp_w32(o + 8u, (0xFF3BDu & ~0x280u) | JCP_PROJECTS << 20 | 0xE00000u | JCP_STORED << 24 | 1u << 25 | JCP_PROJECTS << 26);   /* 0x4000000: SILENCE */   /* 0x2000000: a track's engine and a drum lane's sound, read and set */   /* 0x1000000: steps of any pattern; 0x280: bits 7, 9 had no command (spec 5.2); 0x100 session read, 0x200000 knob batches, 0x400000 sparse steps, 0x800000 PING counters */                                  /* parameters by position, steps, patterns, arrangement, transport, chord steps, playhead and panel (0x2000), sounds of the bank (0x4000), mixer (0x8000), notices of what changes on the unit (0x10000, asked for with flag 2 of HELLO), modes (0x20000), transport start at a song block (0x40000), block settings (0x80000), project slots (0x100000) */
        jcp_w32(o + 12u, 0);                                        /* registry hash: none yet */
        o[16] = BR_PARTS; o[17] = BR_SYNTH_PARTS; o[18] = BR_DRUM_LANES; o[19] = BR_STEPS;
#ifdef BR_PATTERN_SONG
        o[20] = FM1_PATTERN_COUNT; o[21] = FM1_SONG_ENTRIES; o[22] = FM1_SONG_LOOPS;
#else
        o[20] = 1u; o[21] = 0u; o[22] = 0u;                         /* a build without patterns and the arrangement */
#endif
        o[23] = BR_LFOS; o[24] = 2u; o[25] = 0u; o[26] = 1u;
        o[27] = (uint8_t)505u; o[28] = (uint8_t)(505u >> 8); o[29] = JCP_BODY_MAX;
#ifdef FELUCCA_ID
        len = jcp_text(o, 30u, FELUCCA_ID);
#else
        len = jcp_text(o, 30u, "HOST");
#endif
#ifdef FL_APP_UNIT_ID
        /* HELLO bit 2 requests the chip ID after the terminated identity.
         * Reject a floating bus, erased bytes and any other constant fill.
         * Normal discovery never exposes an ID or changes reply length. */
        if ((b[4] & 4u) && len + sizeof fl_unit_id <= JCP_BODY_MAX) {
            for (uint32_t i = 1u; i < sizeof fl_unit_id; ++i) if (fl_unit_id[i] != fl_unit_id[0]) {
                o[25] = sizeof fl_unit_id;
                memcpy(o + len, fl_unit_id, sizeof fl_unit_id);
                len += sizeof fl_unit_id;
                break;
            }
        }
#endif
    } else if (cmd == 0x03u) {                                      /* PING */
        uint16_t c = jcp_changes();
        uint32_t dropped = jcp_dropped_requests();
        o[1] = (uint8_t)br_playing; o[2] = (uint8_t)c; o[3] = (uint8_t)(c >> 8); o[4] = 1u;
        o[5] = (uint8_t)dropped; o[6] = (uint8_t)(dropped >> 8); o[7] = (uint8_t)jcp_tx.unsent; o[8] = (uint8_t)(jcp_tx.unsent >> 8);
        len = 9u;                                                   /* since capability 0x800000: requests that arrived while the buffer was full, replies lost */
    } else if (cmd == 0x41u) {                                      /* STATE */
        len = jcp_state(o);
    } else if (cmd == 0x73u || cmd == 0x74u) {                      /* SOUND_NAME, SOUND_LOAD: track, number in the bank */
        uint32_t p, count;
        if (n != 2u || b[0] >= BR_PARTS) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        p = b[0]; count = p == BR_DRUM_PART ? BR_KIT_BANK_COUNT : BR_BANK_COUNT;
        if (b[1] >= count) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (cmd == 0x73u) {
            o[1] = (uint8_t)count;
            len = jcp_text(o, 2u, br_sel_entry_name(p, b[1]));
            len = jcp_text(o, len, p == BR_DRUM_PART ? "KITS" : br_bank_category(b[1]));
        } else {
            if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
            if (br_sel.active) br_sel_close();
            br_part[p].revision++;
            if (p == BR_DRUM_PART) br_kit_bank_apply(&br_kit_bank[b[1]], &br_part[p].sound);
            else { br_bank_state_t entry; br_bank_state(&br_bank[b[1]], &entry); br_bank_put(&entry, &br_part[p].sound, &br_part[p].mod); }
            RING_PUBLISH(); br_part[p].revision++;
            br_ui.redraw = 1u;
        }
    } else if (cmd == 0x45u || cmd == 0x46u) {                      /* ENGINE: track (its engine now), or track and a place in the list of engines the track takes -> place, engines in the list, MIDI program, the place of the track's engine now, name. ENGINE_SET: track, place; the same reply for the engine set (capability 0x2000000) */
        uint32_t p, preset, count = 0u, want = 255u, at = 255u, chosen = BR_PRESET_COUNT;
        if ((cmd == 0x46u ? n != 2u : n != 1u && n != 2u) || b[0] >= BR_PARTS) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        p = b[0];
        if (cmd == 0x46u) {
            for (preset = 0u; preset < BR_PRESET_COUNT; ++preset) if (br_preset_allowed_on_part(p, preset) && count++ == b[1]) chosen = preset;
            if (chosen == BR_PRESET_COUNT) { o[0] = JCP_BAD_ARGUMENT; goto send; }
            if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
            if (br_sel.active) br_sel_close();                      /* a sound being tried in the browser would be put back over it */
            if (br_part[p].sound.preset != chosen) br_load_preset(p, chosen);   /* what the engine control and a MIDI program change do: only the engine changes */
        }
        want = cmd == 0x45u && n == 2u ? b[1] : 255u; count = 0u; chosen = BR_PRESET_COUNT;
        for (preset = 0u; preset < BR_PRESET_COUNT; ++preset) if (br_preset_allowed_on_part(p, preset)) {
            if (preset == br_part[p].sound.preset) at = count;
            if (want == 255u ? preset == br_part[p].sound.preset : count == want) chosen = preset;
            ++count;
        }
        if (chosen == BR_PRESET_COUNT) { o[0] = want == 255u ? JCP_NOT_AVAILABLE : JCP_BAD_ARGUMENT; goto send; }
        o[1] = (uint8_t)(want == 255u ? at : want); o[2] = (uint8_t)count; o[3] = (uint8_t)chosen; o[4] = (uint8_t)at;
        len = jcp_text(o, 5u, br_sound_name(chosen));               /* as the HOME page writes it */
    } else if (cmd == 0x47u || cmd == 0x48u) {                      /* DRUM_VOICE: lane (its sound now), or lane and choice 0..3 -> choice, choices, the lane's choice now, name. DRUM_VOICE_SET: lane, choice; the same reply (capability 0x2000000) */
        uint32_t lane, choice, now;
        br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
        if ((cmd == 0x48u ? n != 2u : n != 1u && n != 2u) || b[0] >= BR_DRUM_LANES || (n == 2u && b[1] >= BR_DRUM_LANE_CHOICES)) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        lane = b[0]; now = br_drum_lane_choice(kit->drum_voice_mask, lane);
        if (cmd == 0x48u && b[1] != now) {
            if (jcp_hands_on() || br_retrig_editing()) { o[0] = JCP_BUSY; goto send; }
            br_part[BR_DRUM_PART].revision++;                       /* as the lane's sound control does */
            kit->drum_voice_mask = br_drum_set_lane_choice(kit->drum_voice_mask, lane, b[1]);
            RING_PUBLISH(); br_part[BR_DRUM_PART].revision++;
            br_ui.edit_key = 0xFFFFFFFFu; br_ui.redraw = 1u;
            now = b[1];
        }
        choice = n == 2u ? b[1] : now;
        o[1] = (uint8_t)choice; o[2] = BR_DRUM_LANE_CHOICES; o[3] = (uint8_t)now;
        len = jcp_text(o, 4u, br_drum_voice_name[br_drum_lane_voice(lane, choice)]);
    } else if (cmd == 0x43u) {                                      /* MIXER: nothing to read; or track mutes, track solos, drum mutes, drum solos (one bit each) to set */
        uint32_t p, tracks = (1u << BR_PARTS) - 1u, lanes = (1u << BR_DRUM_LANES) - 1u;
        if (n != 0u && n != 4u) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (n && ((b[0] & ~tracks) || (b[1] & ~tracks) || (b[2] & ~lanes) || (b[3] & ~lanes))) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (n) {
            if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
            for (p = 0u; p < BR_PARTS; ++p) {                          /* each cached sound incorporates the mutes and the solos */
                br_part[p].revision++;
                br_part[p].sound.mute = (b[0] >> p) & 1u;
                if (p == BR_DRUM_PART) { br_kit_mute_mask = b[2]; br_kit_solo_mask = b[3]; }
                if (p == BR_PARTS - 1u) br_solo_mask = b[1];
                RING_PUBLISH(); br_part[p].revision++;
            }
            br_ui.redraw = 1u;
        }
        len = jcp_mixer(o);
    } else if (cmd == 0x44u) {                                      /* MODES: nothing to read; or what (0 polyphony, 1 Chord mode), track, on */
        if (n != 0u && n != 3u) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (n) {
            if (b[0] > 1u || b[2] > 1u || (b[0] == 0u && b[1] >= BR_SYNTH_PARTS)) { o[0] = JCP_BAD_ARGUMENT; goto send; }
            if ((b[0] == 0u && !BR_POLY_UI) || (b[0] == 1u && !BR_PRODUCT_SMK37)) { o[0] = JCP_NOT_AVAILABLE; goto send; }
            if (jcp_hands_on() || !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
            if (b[0] == 0u) {                                       /* as OCT- + PLAY does on the HOME page */
                br_part[b[1]].revision++; br_part[b[1]].sound.voice_mode = b[2] ? 2u : 1u;
                RING_PUBLISH(); br_part[b[1]].revision++;
            }
#if BR_PRODUCT_SMK37
            else if ((br_smk_chord_on ? 1u : 0u) != b[2]) br_smk_chord_toggle();       /* as a tap on CHORD does */
#endif
            br_ui.redraw = 1u;
            br_foreground_mutation_end(irq);
        }
        len = jcp_modes(o);
    } else if (cmd == 0x75u || cmd == 0x76u) {                      /* KNOB_GET_MANY / KNOB_SET_MANY: flags (bit 0 text), count, then 5-byte addresses (SET: each with a value s32) */
        uint32_t set = cmd == 0x76u, with_text = n >= 1u && (b[0] & 1u), count = n >= 2u ? b[1] : 0u, item = set ? 9u : 5u, i, at;
        uint8_t turned = br_control_turned;
        if (n < 2u || !count || n != 2u + count * item) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
        if (set && !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        /* answer (and for SET, apply) items in order while the largest item still fits: the count says how many */
        for (i = 0u, len = 2u; i < count && len + 5u + (with_text ? JCP_ITEM_TEXT + 1u : 0u) <= JCP_BODY_MAX; ++i) {
            at = 2u + i * item;
            len = jcp_knob_item(b + at, set, set ? jcp_r32(b + at + 5u) : 0, with_text, o, len);
        }
        o[1] = (uint8_t)i;
        if (set) br_foreground_mutation_end(irq);
        br_control_turned = turned;
    } else if (cmd == 0x36u) {                                      /* STEPS_SPARSE: pattern (255 = the playing one), lane mask, first lane, first step */
        if (n != 4u) { o[0] = JCP_BAD_LENGTH; goto send; }
#if JCP_STORED
        if (b[0] != 255u && b[0] >= FM1_PATTERN_COUNT) { o[0] = JCP_BAD_ARGUMENT; goto send; }       /* any pattern (capability 0x1000000) */
#elif defined(BR_PATTERN_SONG)
        if (b[0] != 255u && b[0] != br_ps_state.active) { o[0] = JCP_BAD_ARGUMENT; goto send; }      /* other patterns: not in this build */
#else
        if (b[0] != 255u && b[0] != 0u) { o[0] = JCP_BAD_ARGUMENT; goto send; }
#endif
        if (b[1] >= 1u << JCP_SPARSE_LANES || b[2] >= JCP_SPARSE_LANES || b[3] >= BR_STEPS) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        jcp_stream.mask = b[1]; jcp_stream.lane = b[2]; jcp_stream.step = b[3]; jcp_stream.pattern = b[0];
        jcp_stream.head = (uint8_t)head; jcp_stream.seq = (uint8_t)seq; jcp_stream.part = 0u; jcp_stream.since = fm1_ms; jcp_stream.on = 1u;
        len = jcp_sparse_fill(o, 0u);                               /* the first part now; the rest from br_jcp_watch */
    } else if (cmd == 0x60u) {                                      /* SESSION_READ: offset u16, count 1..112 -> format u16, total u16, count, bytes */
        uint32_t offset = n == 3u ? (uint32_t)b[0] | (uint32_t)b[1] << 8 : 0u, count = n == 3u ? b[2] : 0u;
        if (n != 3u) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (!count || count > 112u || offset >= sizeof(br_session_t) || count > sizeof(br_session_t) - offset) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (!br_jcp_session_part(offset, count, o + 6u)) { o[0] = JCP_BUSY; goto send; }
        o[1] = (uint8_t)JCP_SESSION_FORMAT; o[2] = (uint8_t)(JCP_SESSION_FORMAT >> 8);
        o[3] = (uint8_t)sizeof(br_session_t); o[4] = (uint8_t)(sizeof(br_session_t) >> 8); o[5] = (uint8_t)count;
        len = 6u + count;
    } else if (cmd == 0x42u) {                                      /* PANEL: track, lane, page, screen: show that page */
        uint32_t count, old;
        if (n != 4u || b[0] >= BR_PARTS || b[1] >= BR_DRUM_LANES || b[2] >= BR_PAGE_COUNT) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
        old = br_ui.part; br_ui.part = b[0];
        { uint32_t page = br_ui.page; br_ui.page = b[2]; count = br_screen_count(); br_ui.page = page; }
        if (b[3] >= count) { br_ui.part = old; o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (old != b[0]) { br_ui.cursor = br_ui.step_bank = 0u; }
        br_ui.lane = b[1]; br_ui.page = b[2]; br_ui.screen[b[2]] = b[3];
        br_ui.edit_key = 0xFFFFFFFFu; br_ui.redraw = 1u;
    } else if (cmd == 0x40u) {                                      /* TRANSPORT: 0 stop, 1 start */
        if ((n != 1u && n != 2u) || b[0] > 1u || (n == 2u && !b[0])) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (br_midi_clock_enabled && !(br_midi_clock_hand && n == 1u)) { o[0] = JCP_NOT_ALLOWED; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        if (br_midi_clock_enabled) {                                /* CLOCK: as PLAY by hand */
            if (!b[0]) br_engine_midi_transport(0xFCu);
            else if (br_playing || !br_engine_clock_hand_start()) { o[0] = br_playing ? JCP_OK : JCP_NOT_ALLOWED; goto send; }
            o[0] = JCP_OK; br_ui.redraw = 1u; goto send;
        }
#endif
#ifdef BR_ARRANGER
        if (n == 2u) {                                              /* start the song at block b[1] (capability 0x40000) */
            int r = br_arranger_play(b[1]);
            o[0] = r == FM1_ARR_OK ? JCP_OK : r == FM1_ARR_RANGE ? JCP_BAD_ARGUMENT : r == FM1_ARR_BUSY ? JCP_BUSY : JCP_NOT_ALLOWED;
            br_ui.redraw = 1u;
            goto send;
        }
#else
        if (n == 2u) { o[0] = JCP_UNSUPPORTED; goto send; }
#endif
        if (!br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        br_playing = b[0]; br_ui.redraw = 1u;
        br_foreground_mutation_end(irq);
    } else if (cmd == 0x70u || cmd == 0x71u || cmd == 0x72u) {      /* KNOB_GET, KNOB_SET, TITLE */
        jcp_saved_t s; br_control_t c; char text[32];
        uint8_t turned = br_control_turned;
        uint32_t part, lane, page, screen, knob, set = cmd == 0x71u, title = cmd == 0x72u, changed = 0u;
        if (n != (set ? 9u : title ? 3u : 5u)) { o[0] = JCP_BAD_LENGTH; goto send; }
        part = b[0]; lane = title ? 0u : b[1]; page = title ? b[1] : b[2]; screen = title ? b[2] : b[3]; knob = title ? 0u : b[4];
        if (!jcp_place_ok(part, lane, page, screen, knob)) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
        if (set && !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        jcp_enter(&s, part, lane, page, screen);
        if (title) {
            len = jcp_text(o, 1u, br_header_title());
            o[len++] = (uint8_t)br_screen_count();
        } else {
            c = br_control(knob);
            if (!c.label || !c.label[0]) o[0] = JCP_NOT_AVAILABLE;
            else if (set) {
                int32_t before = c.value, want = br_clip(jcp_r32(b + 5u), c.low, c.high);
                if (want != c.value) { br_control_turn(knob, want - c.value); c = br_control(knob); changed = 1u; }
                if (c.value != want) o[0] = JCP_NOT_ALLOWED;
                jcp_w32(o + 1u, before); jcp_w32(o + 5u, c.value); len = 9u;
            } else {
                jcp_w32(o + 1u, c.value); jcp_w32(o + 5u, c.low); jcp_w32(o + 9u, c.high);
                o[13] = (uint8_t)(c.text ? 1u : 0u);
                len = jcp_text(o, 14u, c.label);
            }
            if (o[0] != JCP_NOT_AVAILABLE) {                        /* the value as the screen shows it */
                text[0] = 0;
                if (c.text) len = jcp_text(o, len, c.text);
                else { br_control_text(knob, &c, text); len = jcp_text(o, len, text); }
            }
        }
        jcp_leave(&s, page, changed);
        if (set) br_foreground_mutation_end(irq);
        br_control_turned = turned;
    } else if (cmd == 0x30u) {                                      /* STEPS_READ: track, lane, first, count; then, if given, the pattern (255 the playing one) */
        uint32_t i;
        JCP_SNAPSHOT *from = 0;
        if (n != 4u && !(JCP_STORED && n == 5u)) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (b[0] >= BR_PARTS || (b[0] == BR_DRUM_PART ? b[1] >= BR_DRUM_LANES : b[1] != 0u) || b[2] >= BR_STEPS ||
            !b[3] || b[3] > 11u || (uint32_t)b[2] + b[3] > BR_STEPS) { o[0] = JCP_BAD_ARGUMENT; goto send; }
#if JCP_STORED
        if (n == 5u && (o[0] = (uint8_t)jcp_pattern_open(b[4], 0, &from)) != JCP_OK) goto send;
#endif
        o[1] = b[3];
        for (i = 0u; i < b[3]; ++i) jcp_step_get(from, b[0], b[1], b[2] + i, o + 2u + i * JCP_STEP_BYTES);
#if JCP_STORED
        jcp_pattern_close(from);
#endif
        len = 2u + b[3] * JCP_STEP_BYTES;
    } else if (cmd == 0x31u) {                                      /* STEPS_WRITE: track, lane, first, count, records */
        uint32_t i;
        if (n < 4u || (n != 4u + b[3] * JCP_STEP_BYTES && !(JCP_STORED && n == 5u + b[3] * JCP_STEP_BYTES))) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (b[0] >= BR_PARTS || (b[0] == BR_DRUM_PART ? b[1] >= BR_DRUM_LANES : b[1] != 0u) || b[2] >= BR_STEPS ||
            !b[3] || b[3] > 50u || (uint32_t)b[2] + b[3] > BR_STEPS) { o[0] = JCP_BAD_ARGUMENT; goto send; }
#if JCP_STORED
        if (n == 5u + b[3] * JCP_STEP_BYTES) {                      /* a pattern byte after the records (capability 0x1000000) */
            br_pattern_snapshot *to;
            uint32_t good = 0u;
            if (b[n - 1u] != 255u && b[n - 1u] >= FM1_PATTERN_COUNT) { o[0] = JCP_BAD_ARGUMENT; goto send; }
            if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
            if ((o[0] = (uint8_t)jcp_pattern_open(b[n - 1u], 1, &to)) != JCP_OK) goto send;
            if (to) {
                /* A stored pattern: changed in the staging snapshot and encoded back, outside any interrupt
                 * mask (the live fields are not touched). A pattern never used is made here, when a step is
                 * taken: no steps, the playing pattern's track lengths and speeds. */
                o[1] = b[3];
                for (i = 0u; i < b[3]; ++i) {
                    o[2u + i] = (uint8_t)jcp_stored_step_write(to, b[0], b[1], b[2] + i, b + 4u + i * JCP_STEP_BYTES);
                    if (o[2u + i] == JCP_OK) ++good;
                }
                if (good) {
                    int r = br_ps_stored_commit(b[n - 1u], to);
                    if (r != BR_PS_STORED_OK) o[0] = r == BR_PS_STORED_FULL ? JCP_FULL : r == BR_PS_STORED_BUSY ? JCP_BUSY : JCP_NOT_ALLOWED;
                }
                jcp_pattern_close(to);
                if (o[0] == JCP_OK) len = 2u + b[3];
                goto send;
            }
        }
#endif
        if (jcp_hands_on() || !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        br_part[b[0]].revision++;
        o[1] = b[3];
        for (i = 0u; i < b[3]; ++i) o[2u + i] = (uint8_t)jcp_step_write(b[0], b[1], b[2] + i, b + 4u + i * JCP_STEP_BYTES);
        RING_PUBLISH(); br_part[b[0]].revision++;
        br_ui.redraw = 1u;
        br_foreground_mutation_end(irq);
        len = 2u + b[3];
#ifdef BR_PATTERN_SONG
    } else if (cmd == 0x34u) {                                      /* PATTERN_INFO */
        o[1] = br_ps_state.active; o[2] = br_ps_state.queued;
        o[3] = (uint8_t)br_ps_state.used; o[4] = (uint8_t)(br_ps_state.used >> 8); len = 5u;
#if JCP_STORED
        if (n == 1u) {                                              /* with a pattern: used, four track lengths, four speeds, store bytes u16, store limit u16 (capability 0x1000000) */
            br_pattern_snapshot *from;
            uint32_t p, bytes, limit;
            if (b[0] >= FM1_PATTERN_COUNT) { o[0] = JCP_BAD_ARGUMENT; len = 1u; goto send; }
            memset(o + 5u, 0, 9u);
            if (br_ps_state.used >> b[0] & 1u) {
                if ((o[0] = (uint8_t)jcp_pattern_open(b[0], 0, &from)) != JCP_OK) { len = 1u; goto send; }
                o[5] = 1u;
                for (p = 0u; p < 4u && p < BR_PARTS; ++p) {
                    o[6u + p] = (uint8_t)(from ? from->length[p] : br_part[p].length);
                    o[10u + p] = (uint8_t)(from ? from->division[p] : br_part[p].division);
                }
                jcp_pattern_close(from);
            }
            br_ps_stored_usage(&bytes, &limit);
            o[14] = (uint8_t)bytes; o[15] = (uint8_t)(bytes >> 8); o[16] = (uint8_t)limit; o[17] = (uint8_t)(limit >> 8);
            len = 18u;
        }
#endif
    } else if (cmd == 0x33u) {                                      /* PATTERN_SELECT: pattern */
        if (n != 1u || b[0] >= FM1_PATTERN_COUNT) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
#if defined(FM1_PATTERN_TICK_CLAIM) && FM1_PATTERN_TICK_CLAIM
        if (!br_ps_ui_select(b[0])) o[0] = JCP_FULL;
#else
        if (!br_ps_select(b[0])) o[0] = JCP_FULL;
#endif
        br_ui.redraw = 1u;
    } else if (cmd == 0x38u) {                                      /* SONG_READ: blocks and loops, the first 80 bytes of the record */
        fm1_arr_pack_v6(&br_ps_state, o + 1u);
        len = 1u + FM1_SONG_RECORD_V6_BYTES;
    } else if (cmd == 0x39u) {                                      /* SONG_WRITE: those 80 bytes; a block keeps its settings (BLOCK_WRITE) by position */
        if (n != FM1_SONG_RECORD_V6_BYTES) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (br_ps_state.song_enabled && br_playing) { o[0] = JCP_BUSY; goto send; }      /* the song is driving the transport */
        if (jcp_hands_on() || !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        if (!fm1_arr_unpack_v6_keep(&br_ps_state, b)) o[0] = JCP_NOT_ALLOWED;
        else { ++br_ps_state.changes; br_ui.redraw = 1u; }
        br_foreground_mutation_end(irq);
    } else if (cmd == 0x3Au) {                                      /* BLOCK_READ: first block -> count, then mutes, fill, SONG A, SONG B of up to 16 blocks (capability 0x80000) */
        uint32_t count;
        if (n != 1u || b[0] > br_ps_state.song_length) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        count = br_ps_state.song_length - b[0]; if (count > 16u) count = 16u;
        o[1] = (uint8_t)count;
        for (uint32_t i = 0u; i < count; ++i)
            for (uint32_t f = 0u; f < FM1_ARR_FIELDS; ++f)
                o[2u + 4u * i + f] = (uint8_t)fm1_arr_get_block(&br_ps_state, b[0] + i, f);
        len = 2u + 4u * count;
    } else if (cmd == 0x3Bu) {                                      /* BLOCK_WRITE: block, mutes, fill, SONG A, SONG B; allowed while the song plays */
        if (n != 5u) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (b[0] >= br_ps_state.song_length || b[1] > FM1_SONG_MUTE_MASK || b[2] > FM1_SONG_FILL_MAX ||
            b[3] > FM1_SONG_VALUE_MAX || b[4] > FM1_SONG_VALUE_MAX) { o[0] = JCP_BAD_ARGUMENT; goto send; }
        if (jcp_hands_on() || !br_foreground_mutation_begin(&irq)) { o[0] = JCP_BUSY; goto send; }
        for (uint32_t f = 0u; f < FM1_ARR_FIELDS; ++f) (void)fm1_arr_set_block(&br_ps_state, b[0], f, b[1u + f]);
        br_ui.redraw = 1u;
        br_foreground_mutation_end(irq);
#endif
#if JCP_PROJECTS
    } else if (cmd == 0x50u) {                                      /* PROJECT_INFO: the loaded slot + 1 (0 none), slots */
        o[1] = (uint8_t)(es.current + 1); o[2] = ES_SLOTS; len = 3u;
    } else if (cmd == 0x51u || cmd == 0x52u) {                      /* PROJECT_LOAD: slot. PROJECT_SAVE: slot, then a name of up to 12 characters or none */
        if (!n || (cmd == 0x51u && n != 1u)) { o[0] = JCP_BAD_LENGTH; goto send; }
        len = jcp_project(cmd == 0x52u, b[0], b + 1u, n - 1u, o);
        if (cmd == 0x51u && o[0] == JCP_OK) jcp_watch.primed = 0u;  /* everything changed: notices start again from here */
    } else if (cmd == 0x53u) {                                      /* SILENCE: every note and effect tail ends, as the SAVE button does before it acts */
        /* The store is read only while nothing sounds (project read, project list, the delete review), and a
         * held, latched or stuck note or a tail that does not die away kept it shut with no remedy over USB. */
        if (n) { o[0] = JCP_BAD_LENGTH; goto send; }
        if (jcp_hands_on()) { o[0] = JCP_BUSY; goto send; }
        if (br_playing) { o[0] = JCP_PLAYER_ACTIVE; goto send; }
        if (!es_silence_for_save()) o[0] = JCP_BUSY;
        br_ui.redraw = 1u;
#endif
    } else o[0] = JCP_UNKNOWN_COMMAND;
send:
    br_jcp.heard = fm1_ms;
    if (jcp_watch.primed && o[0] == JCP_OK && (cmd == 0x71u || cmd == 0x76u || cmd == 0x31u || cmd == 0x43u || cmd == 0x44u || cmd == 0x39u || cmd == 0x3Bu || cmd == 0x74u || cmd == 0x46u || cmd == 0x48u)) jcp_watch_rebase(cmd, b, n);
    jcp_reply(head, seq, cmd, len);
}

static int br_jcp_frame(const uint8_t *p, uint32_t n)
{
    uint32_t d, i, sum = 0u, length;
    if (n < 4u || p[0] != 0x7Du || p[1] != 0x4Au || p[2] != 0x43u) return 0;
    d = jcp_unpack7(p + 3u, n - 3u, jcp_in, sizeof jcp_in);
    jcp_release();                                                  /* decoded: the receive buffer is free for the next request */
    if (d < 7u || d > sizeof jcp_in || jcp_in[0] != 1u || (jcp_in[1] & 3u) != 0u) return 1;   /* ours, but not a request we know */
    length = (uint32_t)jcp_in[4] | (uint32_t)jcp_in[5] << 8;
    if (length > 505u || d < 7u + length) return 1;                /* packing may leave one spare byte at the end */
    for (i = 0u; i < 6u + length; ++i) sum += jcp_in[i];
    if ((uint8_t)~sum != jcp_in[6u + length]) return 1;
    jcp_handle(jcp_in[1], jcp_in[2], jcp_in[3], jcp_in + 6u, length);
    return 1;
}
#endif
