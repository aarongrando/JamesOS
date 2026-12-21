/* SPDX-License-Identifier: GPL-3.0-only */
/* Reproduce the chord, ringing tail, USB save/load and play-again sequence
 * from build 3506. The load balancer can borrow track and delay memory.
 * The next block must never render a header from before the rebuild. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

void plaits_test_metadata(const void *, uint32_t[9]);

static uint64_t energy;
static void ticks(uint32_t count)
{
    int32_t block[2u * HALF_FRAMES];
    while (count--) {
        br_chord_voice_room = BR_CHORD_VOICES;
        ++fm1_ms;
        br_app_tick();
        memset(block, 0, sizeof block);
        app_audio(block, HALF_FRAMES);
        for (uint32_t i = 0u; i < 2u * HALF_FRAMES; ++i)
            energy += block[i] < 0 ? -(int64_t)block[i] : block[i];
    }
}

static uint8_t request(uint8_t cmd, const uint8_t *body, uint32_t n)
{
    static uint8_t seq;
    uint8_t msg[160] = {1, 0, ++seq, cmd, (uint8_t)n, 0}, wire[32] = {0x7D, 0x4A, 0x43};
    uint32_t i, sum = 0;
    assert(n <= 8);
    if (n) memcpy(msg + 6, body, n);
    for (i = 0; i < 6u + n; ++i) sum += msg[i];
    msg[6u + n] = (uint8_t)~sum;
    uint32_t len = 3u + jcp_pack7(msg, 7u + n, wire + 3);
    jcp_host_len = 0u;
    assert(br_jcp_frame(wire, len) && jcp_host_len >= 13u);
    assert(jcp_unpack7(jcp_host_out + 4, jcp_host_len - 5u, msg, sizeof msg) >= 8u);
    assert(msg[2] == seq && msg[3] == cmd);
    return msg[6];
}

static void valid_fifo(const void *state)
{
    uint32_t words[9];
    assert(state);
    plaits_test_metadata(state, words);
    /* Public calls consume their entire request. At most the remainder of
     * the final native render chunk (12 or 24 frames) can stay queued. */
    assert(words[4] < 24u);
}

static void ringing_chord(void)
{
    uint32_t rendered = 0;
    energy = 0u;
    fm1_in.notes = host_note_pressed = 1u | 1u << 4 | 1u << 7;
    ticks(50);
    assert(br_live_count[0] == 3u && energy);
    valid_fifo(br_dsp[0].plaits);
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part == 0u && !c->pending && c->env.stage != BR_ENV_OFF) {
            valid_fifo(c->header);
            ++rendered;
        }
    }
    assert(rendered == 2u);
    fm1_in.notes = 0u;
    ticks(3);
    assert(!br_live_count[0] && !br_engine_quiet());
}

static void reset_complete(void)
{
    assert(br_engine_quiet() && br_fx_quiet() && !br_fx_delay_lent);
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        assert(c->part == 255u && c->tail_part == 255u && !c->pending);
        assert(!c->header && !c->arena && c->model == 255u);
    }
    ticks(10);
}

int main(void)
{
    const uint8_t hello[8] = {0x34, 0x12, 1, 1, 1, 'T', 0, 0};
    /* This host has only a simulated store. Its initial slot can scan as USED DATA. */
    const uint8_t save[] = {4 | JCP_SAVE_REPLACE, 'C', 'H', 'O', 'R', 'D'}, load[] = {4};
    br_app_init();
    fm1_ms = 2000u;
    br_part[0].sound.voice_mode = 2u;
    br_load_preset(0u, BR_FIRST_PLAITS + 8u);
    ticks(30);
    assert(request(0x01, hello, sizeof hello) == JCP_OK);
    ringing_chord();
    assert(br_quiescent_transaction_begin());
    assert(request(0x52, save, sizeof save) == JCP_BUSY);
    br_quiescent_transaction_end();
    assert(!br_engine_quiet());
    assert(request(0x52, save, sizeof save) == JCP_OK);
    reset_complete();
    ringing_chord();
    assert(request(0x51, load, sizeof load) == JCP_OK);
    reset_complete();
    ringing_chord();
    assert(request(0x53, NULL, 0) == JCP_OK);
    reset_complete();
    ringing_chord();
    puts("USB save, load and silence release ringing chord voices before playback resumes");
    return 0;
}
