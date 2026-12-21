/* SPDX-License-Identifier: GPL-3.0-only
 * Host-only proof. The reference copies and hashes below are test fixtures.
 * They would never be part of a device capture path. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void simulate_worker_gain(int32_t *, uint32_t);
#define POLY_UI_HOST_TEST 1
#include "proof_host.h"

#define FELUCCA_UAC 1
#define FELUCCA_UAC_48K 1
#define FELUCCA_UAC_TONE 0
#undef FM1_UAC_DEVELOPMENT_DIAGNOSTICS
#define FM1_UAC_DEVELOPMENT_DIAGNOSTICS 1
static struct { uint8_t config; } usb = {1};
#include "uac.inc"

static uint32_t tap_count, before_count, gained, packets, max_fill, min_fill = UA_N;
static uint32_t produced, nonzero_packets, full_requests, post_requests;
static uint32_t packet_hash = 2166136261u, local_hash = 2166136261u;
static uint8_t model_worker, toggle_full;
static volatile uint32_t br_fx_output_prescaled;
static FILE *wave, *local;
static uint32_t hash(uint32_t value, const void *src, size_t n)
{
    const uint8_t *p = src;
    while (n--) value = (value ^ *p++) * 16777619u;
    return value;
}

/* The two producers see precisely the same starting state. Compare every FIFO
 * slot (including the ones that must stay untouched), history, phase and cursors. */
#if !STOCK
static void compare_tap(const int32_t *out, uint32_t n)
{
    static uint32_t initial[UA_N], expected[UA_N];
    __typeof__(rs) old_rs = rs;
    __typeof__(uac) old_uac = uac;
    uint32_t w = ua_w, r = ua_r;
    uint8_t selected = br_usb_track.source;
    if (selected) {
        for (unsigned i = 0; i < n; ++i) {
            uac_pair_t frame = uac_source_frame(out, i);
            assert(frame.l == before_mix[2u * i] && frame.r == before_mix[2u * i + 1u]);
        }
    }
    memcpy(initial, ua_ring, sizeof initial);
    br_usb_track.source = 0;
    uac_tap(selected ? before_mix : out, n);
    br_usb_track.source = selected;
    __typeof__(rs) expected_rs = rs;
    __typeof__(uac) expected_uac = uac;
    uint32_t after = ua_w;
    memcpy(expected, ua_ring, sizeof expected);
    ua_w = w;
    rs = old_rs;
    uac = old_uac;
    memcpy(ua_ring, initial, sizeof initial);
    uac_tap(out, n);
    assert(ua_w == after && ua_r == r && !memcmp(expected, ua_ring, sizeof expected));
    assert(!memcmp(&expected_rs, &rs, sizeof rs));
    assert(!memcmp(&expected_uac, &uac, sizeof uac));
    assert(ua_w - ua_r <= UA_N);
    if (ua_w - ua_r > max_fill) max_fill = ua_w - ua_r;
    produced += ua_w - w;
    ++tap_count;
}

#endif

/* Use the device's real decision whether to tap before or after MASTER. */
#define FM1_DEVICE 1
#if !STOCK
#define uac_tap compare_tap
#endif
#include "commit.inc"
#undef uac_tap
#undef FM1_DEVICE

/* In a streamed render CPU1 applies MASTER before the punch stage. The
 * full app here runs serially. worker.c separately exercises the stream join. */
static void simulate_worker_gain(int32_t *out, uint32_t n)
{
    if (model_worker && WORKER_GAIN_REQUEST) {
        fm1_scale_q12_clip_block(out, 2u * n, &master_q12);
        br_fx_output_prescaled = 1;
        ++gained;
    }
}

static void platform_audio_block_done(int32_t *out, uint32_t n)
{
    uint32_t calls = tap_count, commits = audio_block_commits;
    assert(n <= BR_BLOCK);
    int32_t speaker[2 * BR_BLOCK];
    memcpy(speaker, out, 2 * n * sizeof(*out));
    if (!br_fx_output_prescaled) fm1_scale_q12_clip_block(speaker, 2u * n, &master_q12);
    fm1_usb_audio_full ^= toggle_full;
    if (!br_fx_output_prescaled && fm1_usb_audio_full_now()) ++full_requests;
    else ++post_requests;
    device_commit(out, n);
    assert(!br_fx_output_prescaled && !memcmp(speaker, out, 2 * n * sizeof(*out)));
    assert(audio_block_commits == commits + 1);
    if (!STOCK) assert(tap_count == calls + 1);
#if !STOCK
    assert(!br_usb_track.stereo && !br_usb_track.mono);
#endif
}

static void begin(uint8_t request)
{
    assert(request <= BR_PARTS);
#if !STOCK
    br_usb_track.request = request;
#else
    assert(!request);
#endif
    before_count = snapshots;
    memset(before_mix, 0, sizeof before_mix);
    uac_render_start();
}

static void drain(void)
{
    unsigned n = uac_packet(ep4tx);
    assert(n >= 43 && n <= UA_MAXF);
    for (unsigned j = 0; j < n; ++j) nonzero_packets += !!ep4tx[j];
    packet_hash = hash(packet_hash, ep4tx, n * sizeof(*ep4tx));
    if (wave) assert(fwrite(ep4tx, sizeof(*ep4tx), n, wave) == n);
    if (uac.go && ua_w - ua_r < min_fill) min_fill = ua_w - ua_r;
    ++packets;
}

static void source_init(unsigned rate)
{
    uac_stream(1);
    uac_rate_set(rate);
    uac.flowing = 1;
    ua_w = ua_r = UINT32_MAX - 500u; /* counters roll through zero */
}

static void song(unsigned track, unsigned rate)
{
    assert(host_init_resources());
    br_app_init();
    fm1_ms = 2000;
    br_chord_voice_room = 7;
    source_init(rate);
    int32_t out[BR_BLOCK * 2];
    unsigned packet = 1;
    for (unsigned t = 0; t < 510; ++t) {
        if (t == 45) {
            for (unsigned p = 0; p < BR_PARTS; ++p) {
                memset((void *)br_part[p].step, 0, sizeof br_part[p].step);
                if (p < BR_SYNTH_PARTS) {
                    br_sound_t s;
                    br_preset_sound(BR_FIRST_PLAITS + (p == 0 ? 2 : p == 1 ? 0 : 19), &s);
                    s.voice_mode = 2; s.release = 15; s.level = 80;
                    s.pan = 24 + p * 40; s.delay = p == 1 ? 38 : 0; s.reverb = p == 2 ? 50 : 0;
                    br_part[p].sound = s;
                }
                br_part[p].revision += 2;
            }
            br_part[0].fx.mod_engine = BR_MOD_CHORUS;
            br_part[0].fx.mod_mix = 64;
            br_part[0].revision += 2;
        }
        if (t == 68 || t == 69) {
            if (t == 68) { fm1_in.buttons |= 1u << BTN_PLAY; host_pressed |= 1u << BTN_PLAY; }
            else { fm1_in.buttons &= ~(1u << BTN_PLAY); host_released |= 1u << BTN_PLAY; }
        }
        if (t >= 80 && t < 424) {
            const unsigned beat = (t - 80) / 86, pos = (t - 80) % 86;
            const unsigned note[] = {60, 57, 62, 55};
            unsigned key = note[beat];
            unsigned pitches[] = {key, key + 7, key - 24, key + 12, beat % 2 ? 38 : 36, 42};
            const unsigned part[] = {0, 0, 1, 2, 3, 3};
            const unsigned on[] = {0, 0, 0, 14, 0, 41}, off[] = {61, 61, 44, 53, 25, 47};
            for (unsigned j = 0; j < 6; ++j) {
                if (pos == on[j]) br_engine_note_on(part[j], pitches[j], 94);
                if (pos == off[j]) br_engine_note_off(part[j], pitches[j]);
            }
        }
        if (t == 240 || t == 278) {
            br_part[1].sound.mute = t == 240;
            br_part[1].revision += 2;
        }
        if (t == 296 || t == 332) br_punch_effect = t == 296 ? BR_PUNCH_FILTER : 0;
        ++fm1_ms;
        br_app_tick();
        master_q12 = t < 140 ? 2048 : t < 180 ? 0 : t < 265 ? 4096 : 3072;
        fm1_usb_audio_full = (t / 35) & 1u;
        model_worker = (t / 11) & 1u;
        toggle_full = t % 89 == 0;
        br_fx_meter_enable(t % 3 != 0);
        begin(track);
        const uint64_t done = (uint64_t)t * BR_BLOCK * 1000000u / 44100u + (t % 2 ? 5000 : 1000);
        while (packet * 1000u <= done) { drain(); ++packet; }
        assert(platform_audio_render_half(out, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
        assert(audio_block_commits == 1 && snapshots == publications && snapshots - before_count <= 1);
        local_hash = hash(local_hash, out, sizeof out);
        if (local) assert(fwrite(out, sizeof out, 1, local) == 1);
        local_hash = hash(local_hash, &br_master_state, sizeof br_master_state);
        local_hash = hash(local_hash, &br_comp_gain_q15, sizeof br_comp_gain_q15);
        local_hash = hash(local_hash, br_fx_track_stereo, sizeof br_fx_track_stereo);
        local_hash = hash(local_hash, bus, sizeof bus);
        local_hash = hash(local_hash, br_mod_state, sizeof br_mod_state);
    }
    assert(!uac.overruns && !uac.underruns && gained && full_requests && post_requests);
    if (!STOCK) assert(tap_count == 510);
    assert(nonzero_packets && (!track || nonzero[track - 1]));
}

#if !STOCK
#include "scenarios.h"
#endif

int main(int argc, char **argv)
{
    if (argc == 1) {
#if !STOCK
        controls();
        timed();
        switches();
#endif
        return 0;
    }
    assert(argc == 5 && BR_BLOCK == 256 && HALF_FRAMES == BR_BLOCK);
    unsigned track = atoi(argv[1]), rate = atoi(argv[2]);
    wave = fopen(argv[3], "wb");
    local = fopen(argv[4], "wb");
    assert(wave && local);
    song(track, rate);
    assert(!fclose(wave) && !fclose(local));
    if (STOCK) {
        printf("source=%u rate=%u local=%08x usb=%08x\n", track, rate, local_hash, packet_hash);
        return 0;
    }
    printf("source=%u rate=%u local=%08x usb=%08x taps=%u snapshots=%u dry=%u silent=%u worker_gain=%u "
           "pre=%u post=%u frames=%u packets=%u fill=%u..%u nonzero=%u\n",
           track, rate, local_hash, packet_hash, tap_count, snapshots, dry_blocks, skipped,
           gained, full_requests, post_requests, produced, packets, min_fill, max_fill, nonzero_packets);
}
