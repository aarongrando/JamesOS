/* SPDX-License-Identifier: GPL-3.0-only
 * USB AUDIO = MASTER / FULL (tests/run_usb_audio_full.py).
 * USB_FULL_PATH: the actual block commit (platform_audio_block_done, fm1_usb_audio_full_now) taken
 *   from firmware/src/platform.c and the actual USB tap (uac_tap, uac_tap48, the ring and resampler
 *   state) taken from firmware/src/usb.c, driven as the device drives them: app_audio's request to
 *   CPU1, CPU1's gain pass, then the commit on CPU0.
 * USB_FULL_CODEC: the offline project codec (instrument_session_v17.h) carries the setting.
 * otherwise: the app on the host. The setting on TEMPO, knob 4, and its place in the saved project. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(USB_FULL_PATH)
#include "../firmware/src/audio_level.h"

#define FM1_DEVICE 1
#define FELUCCA_UAC 1
#define FELUCCA_UAC_48K 1
#define FELUCCA_UAC_TONE 0
#define FM1_UAC_DEVELOPMENT_DIAGNOSTICS 0
#define HALF_FRAMES 256u
#define RING_PUBLISH() ((void)0)
#define N 256u

static volatile int32_t master_q12 = 2048;
static uint32_t audio_block_commits, idle_zero;
volatile uint32_t br_fx_output_scale_request, br_fx_output_prescaled;
#define BR_IDLE_OUT_ZERO() idle_zero

#include "usb_audio_full_usb_state.inc"     /* usb.c: the ring, the stream state, the resampler history */
#include "usb_audio_full_switch.inc"        /* platform.c: BR_USB_AUDIO_FULL and the setting */
#if BR_USB_TRACK_CAPTURE
/* The isolated tap does not link the mixer that owns this object. */
br_usb_track_t br_usb_track;
#endif
#include "usb_audio_full_usb_tap.inc"       /* usb.c: uac_s16, uac_input_s16, uac_tap48, uac_tap */
#include "usb_audio_full_commit.inc"        /* platform.c: fm1_usb_audio_full_now, platform_audio_block_done */

#if !BR_USB_AUDIO_FULL
#error "this test is for builds with USB AUDIO = FULL"
#endif

static int32_t clip(int32_t v) { return v > 32767 ? 32767 : v < -32767 ? -32767 : v; }

/* Keep the expected speaker signal independent of both block paths. */
static void reference_gain(int32_t *b)
{
    for (uint32_t i = 0u; i < 2u * N; ++i) {
        int64_t p = (int64_t)b[i] * master_q12;
        b[i] = clip((int32_t)((p + (p < 0 ? -2048 : 2048)) / 4096));
    }
}

/* A block with samples inside and outside the 16-bit range (hot effects and makeup stay wide until the clip). */
static void fill(int32_t *b, uint32_t seed)
{
    uint32_t i, x = seed * 2654435761u + 1u;
    for (i = 0u; i < 2u * N; ++i) {
        x = x * 1664525u + 1013904223u;
        b[i] = (int32_t)(x >> 15) % 50000;
        if (x & 0x100u) b[i] = -b[i];
    }
    b[0] = 32767; b[1] = -32768; b[2] = 32768; b[3] = -40000; b[4] = 40000; b[5] = -32767; b[6] = 0; b[7] = 1;
    b[8] = INT32_MIN; b[9] = INT32_MAX; b[10] = -1;
}

static void stream(uint32_t feed, uint32_t r48)
{
    memset(ua_ring, 0x55, sizeof ua_ring);
    memset(&rs, 0, sizeof rs);
    ua_w = ua_r = 0u;
    uac.feed = (uint8_t)feed; uac.ring48 = uac.r48 = (uint8_t)r48;
}

/* One block as the device renders it. app_audio asks CPU1 for the gain (dinghy.c: the request is
 * !fm1_usb_audio_full_now()); `switch_to` >= 0 changes the setting between the request and the commit,
 * as a knob turn in the foreground can. Returns the frames the tap wrote. */
static uint32_t block(int32_t *b, int32_t switch_to)
{
    uint32_t before = ua_w, commits = audio_block_commits;
    br_fx_output_scale_request = BR_OUTPUT_SCALE_REQUEST;
    br_fx_output_prescaled = 0u;
    if (br_fx_output_scale_request) {                   /* CPU1's stream job: the same gain and clip */
        fm1_scale_q12_clip_block(b, 2u * N, &master_q12);
        br_fx_output_prescaled = 1u;
    }
    if (switch_to >= 0) fm1_usb_audio_full = (uint8_t)switch_to;
    platform_audio_block_done(b, N);
    assert(!br_fx_output_prescaled && audio_block_commits == commits + 1u);
    return ua_w - before;
}

static void ring_frames(uint32_t from, uint32_t n, int16_t *lr)
{
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t f = ua_ring[(from + i) & (UA_N - 1u)];
        lr[2u * i] = (int16_t)(uint16_t)f; lr[2u * i + 1u] = (int16_t)(uint16_t)(f >> 16);
    }
}

static const int32_t gains[] = {0, 1, 215, 1000, 2048, 4088, 4095, 4096, 4097, 8192, 65535};
#define GAINS (sizeof gains / sizeof gains[0])

int main(void)
{
    static int32_t in[2u * N], b[2u * N], want[2u * N];
    static int16_t got[2u * 2u * N], ref[2u * 2u * N];
    uint32_t g, i, full;

    /* 1. No computer records: MASTER and FULL are the same thing. CPU1 is asked for the gain, the
     *    output is the knob's, the ring is not written. */
    for (full = 0u; full < 2u; ++full) for (g = 0u; g < GAINS; ++g) {
        stream(0u, 0u); fm1_usb_audio_full = (uint8_t)full; master_q12 = gains[g];
        fill(in, g); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
        reference_gain(want);
        assert(!fm1_usb_audio_full_now() && BR_OUTPUT_SCALE_REQUEST == 1u);
        assert(block(b, -1) == 0u && !memcmp(b, want, sizeof b));
        for (i = 0u; i < UA_N; ++i) assert(ua_ring[i] == 0x55555555u);
    }

    /* 2. MASTER while a computer records, 44.1 kHz: the recording is the output after the knob. */
    for (g = 0u; g < GAINS; ++g) {
        stream(1u, 0u); fm1_usb_audio_full = 0u; master_q12 = gains[g];
        fill(in, g); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
        reference_gain(want);
        assert(BR_OUTPUT_SCALE_REQUEST == 1u && block(b, -1) == N && !memcmp(b, want, sizeof b));
        ring_frames(0u, N, got);
        for (i = 0u; i < 2u * N; ++i) assert(got[i] == want[i]);
    }

    /* 3. FULL while a computer records, 44.1 kHz: at every knob position the recording is what MASTER
     *    records with the gain at 4096 (the clip alone), and the speaker output is the knob's as before.
     *    CPU1 is not asked for the gain: CPU0 applies it after the tap. */
    for (g = 0u; g < GAINS; ++g) {
        stream(1u, 0u); fm1_usb_audio_full = 1u; master_q12 = gains[g];
        fill(in, g); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
        reference_gain(want);
        assert(fm1_usb_audio_full_now() && BR_OUTPUT_SCALE_REQUEST == 0u);
        assert(block(b, -1) == N && !memcmp(b, want, sizeof b));
        ring_frames(0u, N, got);
        for (i = 0u; i < 2u * N; ++i) assert(got[i] == clip(in[i]));
        /* the same block through MASTER at 4096 */
        stream(1u, 0u); fm1_usb_audio_full = 0u; master_q12 = 4096;
        memcpy(b, in, sizeof b); assert(block(b, -1) == N);
        ring_frames(0u, N, ref);
        assert(!memcmp(got, ref, 2u * N * sizeof got[0]));
    }

    /* 4. The setting changes between the request and the commit. Either way the block gets the gain
     *    once and one tap. MASTER -> FULL: CPU1 has scaled it already, so it is recorded after the knob
     *    (the old setting, for this one block). FULL -> MASTER: CPU0 scales it and it is recorded after
     *    the knob (the new setting). */
    for (g = 0u; g < GAINS; ++g) for (full = 0u; full < 2u; ++full) {
        stream(1u, 0u); fm1_usb_audio_full = (uint8_t)full; master_q12 = gains[g];
        fill(in, 7u + g); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
        reference_gain(want);
        assert(block(b, (int32_t)!full) == N && !memcmp(b, want, sizeof b));
        ring_frames(0u, N, got);
        for (i = 0u; i < 2u * N; ++i) assert(got[i] == want[i]);
    }

    /* 5. A recording starts and stops with FULL set. The stream state is sampled when a half starts
     *    (uac_render_start), so it is the same at the request and at the commit; each block still gets
     *    the gain once, and only the blocks of the recording are tapped, before the knob. */
    {
        static const uint8_t feed[] = {0, 0, 1, 1, 1, 0, 1, 0, 0};
        uint32_t w = 0u;
        stream(0u, 0u); fm1_usb_audio_full = 1u; master_q12 = 1000;
        for (g = 0u; g < sizeof feed; ++g) {
            uac.feed = feed[g]; ua_r = ua_w;             /* the computer keeps up */
            fill(in, 20u + g); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
            reference_gain(want);
            assert(BR_OUTPUT_SCALE_REQUEST == !feed[g]);
            assert(block(b, -1) == (feed[g] ? N : 0u) && !memcmp(b, want, sizeof b));
            if (feed[g]) {
                ring_frames(w, N, got);
                for (i = 0u; i < 2u * N; ++i) assert(got[i] == clip(in[i]));
                w += N;
            }
        }
    }

    /* 6. 48 kHz. The resampler keeps its input as 16-bit words, so the samples FULL hands it before the
     *    clip must be clamped on the way in, not wrapped. The recording equals MASTER at 4096 frame for
     *    frame over several blocks (the history and phase carry across), and a steady over-range input
     *    comes out at the ceiling with its sign. */
    {
        uint32_t frames_full = 0u, frames_master = 0u, k;
        stream(1u, 1u); fm1_usb_audio_full = 1u; master_q12 = 300;
        for (k = 0u; k < 3u; ++k) {
            fill(in, 40u + k); memcpy(b, in, sizeof b); memcpy(want, in, sizeof want);
            reference_gain(want);
            ua_r = ua_w - (ua_w > 64u ? 64u : ua_w);
            i = block(b, -1); assert(i >= N && i <= N + N / 8u + 2u && !memcmp(b, want, sizeof b));
            frames_full += i;
        }
        {   /* the whole run again through MASTER at 4096, compared from the ring's last 512 frames */
            static int16_t a_tail[2u * 512u], b_tail[2u * 512u];
            ring_frames(frames_full - 512u, 512u, a_tail);
            stream(1u, 1u); fm1_usb_audio_full = 0u; master_q12 = 4096;
            for (k = 0u; k < 3u; ++k) {
                fill(in, 40u + k); memcpy(b, in, sizeof b);
                ua_r = ua_w - (ua_w > 64u ? 64u : ua_w);
                frames_master += block(b, -1);
            }
            assert(frames_master == frames_full);
            ring_frames(frames_master - 512u, 512u, b_tail);
            assert(!memcmp(a_tail, b_tail, sizeof a_tail));
        }
        stream(1u, 1u); fm1_usb_audio_full = 1u; master_q12 = 300;
        for (i = 0u; i < N; ++i) { b[2u * i] = 40000; b[2u * i + 1u] = -40000; }
        i = block(b, -1); ring_frames(0u, i, got);
        for (k = 2u * 16u; k < 2u * i; k += 2u)          /* past the resampler's start-up */
            assert(got[k] >= 32700 && got[k + 1u] <= -32700);
    }

    /* 7. The idle shortcut: an all-zero block is not scaled; with FULL it is still handed to the
     *    recording (silence), once. */
    stream(1u, 0u); fm1_usb_audio_full = 1u; master_q12 = 1000; idle_zero = 1u;
    memset(b, 0, sizeof b);
    assert(block(b, -1) == N);
    for (i = 0u; i < N; ++i) assert(ua_ring[i] == 0u);
    idle_zero = 0u;

    puts("usb audio full (commit and tap): ok");
    return 0;
}

#elif defined(USB_FULL_CODEC)
#include "../firmware/src/instrument_session_v17.h"

int main(void)
{
    static br_session_v17_t v, w;
    static uint8_t plain[BR_V17_TOTAL_LEN], full[BR_V17_TOTAL_LEN];
    uint32_t clamps = 0u, i, differ = 0u, at = 0u;
    br_v17_defaults(&v);
    assert(br_v17_encode(&v, plain, sizeof plain, &clamps) == BR_V17_TOTAL_LEN);
    v.usb_audio_full = 1u;
    assert(br_v17_encode(&v, full, sizeof full, &clamps) == BR_V17_TOTAL_LEN && !clamps);
    for (i = 0u; i < BR_V17_TOTAL_LEN; ++i) if (plain[i] != full[i]) { ++differ; at = i; }
    /* one bit: track 1, route-enable byte 5 (block byte 68 + 5), mask 0x10 */
    assert(differ == 1u && (plain[at] ^ full[at]) == 0x10u);
    assert(at == BR_V17_HEADER_LEN + 3u * BR_V17_SECTION_HEADER_LEN + BR_V17_GLOBAL_BYTES + BR_V17_MASTER_BYTES + 68u + 5u);
    assert(br_v17_decode(full, sizeof full, &w, &clamps) == BR_V17_OK && w.usb_audio_full == 1u && !clamps);
    assert(br_v17_decode(plain, sizeof plain, &w, &clamps) == BR_V17_OK && w.usb_audio_full == 0u && !clamps);
    {   /* CLOCK SOURCE = SEND USB (2) beside it: the next bit, 0x20, and the clock row written 0 */
        static uint8_t send[BR_V17_TOTAL_LEN];
        v.usb_audio_full = 0u; v.global.midi_clock_in = 2;
        assert(br_v17_encode(&v, send, sizeof send, &clamps) == BR_V17_TOTAL_LEN && !clamps);
        for (i = 0u, differ = 0u; i < BR_V17_TOTAL_LEN; ++i) if (plain[i] != send[i]) { ++differ; assert(i == at && (plain[i] ^ send[i]) == 0x20u); }
        assert(differ == 1u);
        assert(br_v17_decode(send, sizeof send, &w, &clamps) == BR_V17_OK && w.global.midi_clock_in == 2 && !w.usb_audio_full && !clamps);
        assert(br_v17_decode(plain, sizeof plain, &w, &clamps) == BR_V17_OK && w.global.midi_clock_in == 0);
    }
    puts("usb audio full (offline codec): ok");
    return 0;
}

#else   /* ---- the app on the host ---- */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main

#if !BR_USB_AUDIO_FULL
#error "this test is for builds with USB AUDIO = FULL"
#endif

int main(void)
{
    br_session_t s, t;
    uint32_t at, p, i;

    br_app_init(); fm1_ms = 9000u;
    assert(!fm1_usb_audio_full);                                       /* power-on: MASTER */
    br_ui.page = BR_PAGE_MIX; br_ui.screen[BR_PAGE_MIX] = 2u;
    assert(br_screen_count() == 9u);                                   /* no new screen */
    assert(!strcmp(br_header_title(), "TEMPO"));
    { br_control_t c = br_control(0u); assert(!strcmp(c.label, "BPM")); }
    { br_control_t c = br_control(1u); assert(!strcmp(c.label, "SWING")); }
    { br_control_t c = br_control(2u); assert(!strcmp(c.label, "CLOCK SOURCE")); }
    { br_control_t c = br_control(3u); assert(!strcmp(c.label, "USB AUDIO") && !strcmp(c.text, "MASTER") && c.low == 0 && c.high == (BR_USB_TRACK_CAPTURE ? 5 : 1) && c.value == 0); }
    {   /* the knob changes nothing else on the screen */
        uint32_t bpm = br_bpm, swing = br_swing, clock = br_midi_clock_enabled;
        br_control_turn(3u, 1); assert(fm1_usb_audio_full == 1u);
        { br_control_t c = br_control(3u); assert(!strcmp(c.text, "FULL") && c.value == 1); }
#if BR_USB_TRACK_CAPTURE
        const char *const labels[] = {"TRACK 1", "TRACK 2", "TRACK 3", "KIT"};
        for (int i = 0; i < 4; ++i) {
            fm1_ms += 1000u;
            br_control_turn(3u, 1);
            br_control_t c = br_control(3u);
            assert(c.value == 2 + i && !strcmp(c.text, labels[i]));
            assert(fm1_usb_audio_full == 1u && br_usb_track.request == i + 1);
        }
#endif
        fm1_ms += 1000u; br_control_turn(3u, 5); assert(fm1_usb_audio_full == 1u);
        assert(br_control(3u).value == br_control(3u).high);
        assert(br_bpm == bpm && br_swing == swing && br_midi_clock_enabled == clock);
    }
    br_ui.redraw = 1u; br_draw();                                      /* the screen draws with the knob */

    /* Saved with the project: one bit after track 1's two patches, format version unchanged. */
    assert(br_capture(&s) && br_session_valid(&s) && br_v17_rd16(s.b + 4) == BR_V17_VERSION);
    at = br_v17_wire_at(BR_V17_ROW(T, route_enabled), 0u, 5u);
    assert(BR_V17_USB_FULL_BIT == 38u && (s.b[at] & 0x10u));
    fm1_usb_audio_full = 0u;
    assert(br_restore(&s) && fm1_usb_audio_full == 1u);
    assert(br_control(3u).value == 1 && !strcmp(br_control(3u).text, "FULL"));
    assert(br_capture(&t) && !memcmp(&s, &t, sizeof s));

    /* MASTER writes the record 1.0 writes: clearing the bit by hand gives the same bytes. */
    t = s; t.b[at] &= (uint8_t)~0x10u;
    fm1_ms += 1000u; br_control_turn(3u, -1); assert(!fm1_usb_audio_full);
    assert(br_capture(&s) && !memcmp(&s, &t, sizeof s));
    fm1_usb_audio_full = 1u;
    assert(br_restore(&s) && !fm1_usb_audio_full);                     /* a record without the bit: MASTER */

    /* The patches beside the bit keep their values with it set, and the bit survives them at their
     * largest values; no other track's spare bits are written. */
    for (p = 0u; p < BR_PARTS; ++p) for (i = 0u; i < 2u; ++i) {
        volatile br_route_config_t *patch = &br_part[p].mod.route[BR_ROUTES + i];
        patch->source = BR_SOURCE_LFO1; patch->target = 1u; patch->amount = -127; patch->enabled = 1u;
    }
    fm1_usb_audio_full = 1u;
    assert(br_capture(&s) && br_restore(&s) && fm1_usb_audio_full == 1u);
    for (p = 0u; p < BR_PARTS; ++p) for (i = 0u; i < 2u; ++i) {
        volatile br_route_config_t *patch = &br_part[p].mod.route[BR_ROUTES + i];
        assert(patch->source == BR_SOURCE_LFO1 && patch->target == 1u && patch->amount == -127 && patch->enabled == 1u);
    }
    for (p = 0u; p < BR_PARTS; ++p)
        for (i = 5u; i < 8u; ++i) {
            uint32_t byte = s.b[br_v17_wire_at(BR_V17_ROW(T, route_enabled), p, i)];
            /* patch bits end at upper bit 37 (byte 5, 0x08); above them only track 1's bit 38 */
            assert((byte & (i == 5u ? 0xe0u : 0xfeu)) == 0u);
            assert(i != 5u || ((byte >> 4) & 1u) == (p == 0u));
        }
    assert(br_v17_clamps == 0u);

    /* A record older than the packed patches (v17) has no such bit: MASTER. */
    fm1_usb_audio_full = 1u;
    assert(br_capture(&s) && (s.b[at] & 0x10u));
    s.b[4] = (uint8_t)BR_V17_LEGACY_VERSION; s.b[5] = (uint8_t)(BR_V17_LEGACY_VERSION >> 8);
    if (br_restore(&s)) assert(!fm1_usb_audio_full);

    puts("usb audio full (setting and project): ok");
    return 0;
}
#endif
