/* SPDX-License-Identifier: GPL-3.0-only */
/* MIDI notes whose note-offs are lost (a pulled cable, a sender switched off with a key down).
 *  1. After SILENCE (JCP 53, and the SAVE button's silence by hand), striking one of those notes again and
 *     letting go ends it: the silence must not leave the lost note-off expected, or that off is taken for
 *     the old strike and the new one hangs.
 *  2. Active Sensing on the MIDI in jack (FM-1): once a sender has sent it (0xFE), more than BR_MIDI_SENSING_MS
 *     with no byte at all ends the jack's notes and forgets their note-offs. USB notes stay held.
 * Either product: tests/poly_ui_host.h; see tests/run_midi_lost_offs.py. */
#define BR_MIDI_CLOCK 1
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>

static unsigned failed;
#define CHECK(c, what) do { if (!(c)) { fprintf(stderr, "FAIL: %s\n", what); ++failed; } } while (0)
static void incoming(uint8_t status, uint8_t d1, uint8_t d2)
{
    assert(mq_w - mq_r < 64u);
    mq[mq_w % 64u][0] = status; mq[mq_w % 64u][1] = d1; mq[mq_w % 64u][2] = d2;
    ++mq_w;
}
#if BR_CAP_DIN_MIDI
/* The device parser, including its four-byte poll budget. Only the DMA counter and
 * shared ring hardware are stand-ins. Transfer received packets to host.c's input. */
#define MQ 64u
static uint32_t mi_r, mi_w, midi_in_time_q[MQ], midi_in_q[MQ], midi_in_generation_q[MQ];
static uint32_t dma_write, dma_unread;
static void fm1_uart1_midi_init(volatile uint8_t *ring, uint32_t size) { (void)ring; assert(size == 128u); }
static uint32_t fm1_uart1_rx_take(void) { uint32_t n = dma_unread; dma_unread = 0u; return n; }
#include "../firmware/src/midi_uart.c"
static void wire_poll(void)
{
    uart_midi_poll();
    while (mi_r != mi_w) {
        uint32_t pkt = midi_in_q[mi_r++ % MQ];
        incoming(pkt >> 8, pkt >> 16, pkt >> 24);
    }
}
static void wire(const uint8_t *data, unsigned n)
{
    while (n--) { um_ring[dma_write++ % UM_RING] = *data++; ++dma_unread; }
    wire_poll();
}
#define WIRE(...) wire((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))
#else
#define wire_poll() ((void)0)
#endif
static int32_t blk[2u * HALF_FRAMES];
static void tick(void)
{
    br_chord_voice_room = 7u;
    ++fm1_ms; wire_poll(); br_app_tick();
    memset(blk, 0, sizeof blk); app_audio(blk, HALF_FRAMES);
}
static void ticks(uint32_t n) { while (n--) tick(); }
static void midi(uint8_t status, uint8_t d1, uint8_t d2) { br_midi(status, d1, d2); ticks(3); }
static int held(uint32_t p) { return br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE; }

static void lost_after_changes(void)
{
    for (unsigned reason = 0; reason < 3; ++reason) {
        midi(0x90, 60, 100);
        if (!reason) { br_midi_channel_set(0,2); br_midi_channel_set(0,1); }
        else if (reason == 1) { br_mpe_set(1); br_mpe_set(0); }
        else br_midi_before_session_restore();
        ticks(12); assert(!held(0));
        midi(0x90, 60, 100); ticks(20); assert(held(0));
        midi(0x80, 60, 0); ticks(100);
        CHECK(!held(0) && !br_live_count[0], "a single off ends the first re-strike after a lost off");
        midi(0x80, 60, 0);
    }
}
static void quiet_silence(void)
{
    for (unsigned reason = 0; reason < 3; ++reason) {
        uint8_t pitch = 60u + reason;
        midi(0x90, pitch, 100);
        if (!reason) { br_midi_channel_set(0,15); br_midi_channel_set(0,1); }
        else if (reason == 1) { br_mpe_set(1); br_mpe_set(0); }
        else br_midi_before_session_restore();
        ticks(2000);
        assert(br_engine_quiet() && br_fx_quiet());
        assert(br_midi_route_find(&br_midi_routes, 1u, pitch));
        br_midi_paused = 1u;
        assert(br_quiescent_transaction_begin());
        assert(!es_silence_for_save());   /* a refused mutation keeps the old ownership */
        br_quiescent_transaction_end();
        assert(br_midi_route_find(&br_midi_routes, 1u, pitch));
        assert(es_silence_for_save());
        CHECK(br_midi_paused, "quiet SILENCE keeps the paused sequencer position");
        br_midi_paused = 0u;
        CHECK(!br_midi_route_find(&br_midi_routes, 1u, pitch), "quiet SILENCE retires lost offs");
        midi(0x90, pitch, 100); ticks(25); assert(held(0));
        midi(0x80, pitch, 0);
        CHECK(!held(0) && !br_live_count[0], "post-SILENCE off has no grace delay");
        ticks(60);
    }
}
static void rapid_restrikes(void)
{
    const uint8_t lengths[] = {5,25,50,100};
    br_midi_channel_set(1, 1);
    for (unsigned i = 0; i < sizeof lengths; ++i) {
        uint32_t ms = lengths[i];
        for (unsigned repeat = 0; repeat < 3; ++repeat) {
            incoming(0x90, 60, 100); ticks(ms);
            assert(br_live_count[0] && br_live_count[1]);
            br_midi_before_session_restore(); ticks(2);
            incoming(0x90, 60, 100); ticks(ms);
            incoming(0x80, 60, 0); ticks(1);
            assert(br_live_count[0] && br_live_count[1]); /* potentially an old off */
            if (repeat == 0u) {
                /* A second off is definitive, even for a short tap. */
                incoming(0x90, 60, 0); ticks(2);
            } else if (repeat == 1u) {
                /* A third press replaces the uncertain strike. Its old deadline
                 * must not kill this held note, even across a MIDI clock. */
                incoming(0x90, 60, 100); ticks(ms);
                incoming(0xf8, 0, 0); ticks(100);
                CHECK(br_live_count[0] == 1u && br_live_count[1] == 1u, "old off cannot end a newer held press");
                incoming(0x80, 60, 0); ticks(2);
            } else ticks(52); /* Only one off ever came. */
            CHECK(!br_live_count[0] && !br_live_count[1] && !br_midi_route_held(&br_midi_routes, 1u, 60u),
                  "both destinations release a short tap with a lost or delayed off");
        }
    }
    br_midi_channel_set(1, 2); ticks(3);
}
static void staggered_releases(void)
{
    /* Two held notes stopped by a load. The first late off must not set the
     * second note's deadline. Its new strike should be immune to either timer. */
    br_midi_channel_set(1, 1); ticks(3);
    incoming(0x90, 60, 100); incoming(0x90, 64, 100); ticks(4);
    br_midi_before_session_restore(); ticks(3);
    incoming(0x90, 60, 100); incoming(0x90, 64, 100); ticks(4);
    incoming(0x80, 60, 0); ticks(44);
    incoming(0x80, 64, 0); ticks(9);
    CHECK(!br_midi_route_held(&br_midi_routes, 1u, 60u) &&
          br_midi_route_held(&br_midi_routes, 1u, 64u) == 3u &&
          br_live_count[0] == 1u && br_live_count[1] == 1u,
          "staggered ambiguous offs have independent deadlines");
    incoming(0x90, 64, 100); ticks(65);
    CHECK(br_live_count[0] == 1u && br_live_count[1] == 1u, "earlier deadline cannot cut a later strike");
    incoming(0x80, 64, 0); ticks(3);
    CHECK(!br_live_count[0] && !br_live_count[1], "latest strike ends immediately");
    br_midi_channel_set(1, 2); ticks(3);
}
static void mass_release(void)
{
    br_midi_channel_set(1, 1); br_midi_channel_set(2, 1); ticks(5);
    uint32_t drops = br_dropped_events;
    for (uint32_t cc = 120; cc <= 123; cc += 3) {
        host_note_pressed = fm1_in.notes = 1u << 3; ticks(8);
        for (uint8_t n = 0; n < BR_MIDI_ROUTE_NOTES; ++n) incoming(0x90, n, 90);
        ticks(12); assert(mq_w == mq_r && br_live_count[1] == 64);
        incoming(0xb0, cc, 0); ticks(12);
        CHECK(br_live_count[0] == 1u && !br_live_count[1] && !br_live_count[2] && br_ui.held_note[3],
              "64 offs on three tracks preserve the local key");
        CHECK(br_event_read == br_event_write && br_dropped_events == drops && !br_midi_routes.release_cursor,
              "panic fan-out does not overflow the ring");
        fm1_in.notes = 0; ticks(3);
        assert(!br_live_count[0]);
    }
    br_midi_channel_set(1, 2); br_midi_channel_set(2, 3); ticks(5);
}
static void guarded_key_release(void)
{
    br_part[0].sound.voice_mode = 2u; ticks(16);
    host_note_pressed = fm1_in.notes = (1u<<3) | (1u<<5);
    ticks(15); assert(br_ui.held_note[3] && br_ui.held_note[5] && br_live_count[0] == 2u);
    fm1_in.notes = (1u<<3);
    br_app_test_inject_fault_before_mutation = 1u;
    br_app_tick();
    assert(br_engine_pipeline_uncontained_fault_get() && br_ui.held_note[5]);
    /* Model the refusal ending on the host. Production fault handling is unchanged. */
    br_pipeline_uncontained_fault = 0;
    ticks(15);
    CHECK(!br_ui.held_note[5] && br_ui.held_note[3] && br_live_count[0] == 1u,
          "a refused key-up is retried and releases only its chord voice");
    fm1_in.notes = 0u; ticks(15);
    CHECK(!br_live_count[0] && br_event_read == br_event_write, "guard retry leaves no voice or event");
}
static void loaded_transport(void)
{
    br_part[0].sound.voice_mode = 2u;
    br_midi_clock_enabled = 1u; br_midi_clock_hand = 0u;
    uint32_t drops = br_dropped_events;
    for (unsigned cmd = 0xfau; cmd <= 0xfbu; ++cmd) {
        incoming(0x90, 60, 100); incoming(0x90, 67, 100); incoming(0x90, 71, 100);
        ticks(20); assert(br_live_count[0] == 3u);
        incoming(cmd, 0, 0);
        incoming(0x80, 71, 0); incoming(0x90, 67, 0); incoming(0x80, 60, 0);
        ticks(20);
        CHECK(br_playing && !br_live_count[0] && br_event_read == br_event_write &&
              mq_r == mq_w && br_dropped_events == drops, "polyphonic transport event ring drains in order");
        incoming(0xfc, 0, 0); ticks(20); assert(!br_playing);
    }
    br_midi_clock_enabled = 0u;
}
/* As on the device, use the clock follower's timestamped event path with a
 * real audio block cadence. Hold a chord through both transport boundaries. */
static void clock_transport(void)
{
    uint32_t drops = br_dropped_events, edge = 0, pulse = 0, running = 0, release_tail = 0;
    /* Establish a paused position explicitly. A clock source change alone
     * would discard the old pause and conceal a restart killing live keys. */
    br_midi_clock_enabled = 0u; ticks(2);
    br_midi_clock_enabled = 1u;
    incoming(0xfa, 0, 0); ticks(6);
    incoming(0xfc, 0, 0); ticks(6);
    assert(!br_playing && br_midi_paused);
    memset(&br_clock_experiment, 0, sizeof br_clock_experiment);
    br_engine_clock_dma_edge(0, 0, BR_BLOCK);
    for (uint32_t b = 0u; b < 340u; ++b) {
        br_chord_voice_room = 7u;
        if (b == 4 || b == 184) {
            br_midi(0x90, 60, 100); br_midi(0x90, 64, 100); br_midi(0x90, 67, 100);
        }
        while (pulse <= edge) {
            br_engine_clock_midi_event(0xf8, pulse, br_midi_clock_generation);
            pulse += 500000u;
        }
        if (b == 20 || b == 200) {
            assert(br_live_count[0] == 3);
            br_engine_clock_midi_event(b == 20 ? 0xfa : 0xfb, edge, br_midi_clock_generation);
        }
        if (b == 80 || b == 260) {
            CHECK(br_playing && br_live_count[0] == 3, "clock transport keeps the held chord");
            running += !!br_playing;
            br_midi(0x80, 60, 0); br_midi(0x80, 64, 0); br_midi(0x80, 67, 0);
            release_tail = br_event_write;
        }
        /* A fresh F8 may already be waiting. All three offs must have drained. */
        if (b == 84 || b == 264)
            CHECK(!br_live_count[0] && (int32_t)(br_event_read - release_tail) >= 0, "clock and chord releases drain");
        if (b == 130 || b == 300) {
            br_engine_clock_midi_event(0xfc, edge, br_midi_clock_generation);
        }
        memset(blk, 0, sizeof blk); assert(app_audio(blk, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
        edge = (uint32_t)((uint64_t)(b + 1u) * BR_BLOCK * 24000000u / FS);
        br_engine_clock_dma_edge(edge, (b + 1u) & 1u, BR_BLOCK);
    }
    CHECK(running == 2u && !br_playing && br_dropped_events == drops &&
          br_event_read == br_event_write, "timestamped start and continue under polyphony");
    br_midi_clock_enabled = 0u;
}
int main(void)
{
    br_app_init(); fm1_ms = 2000;
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channels[i] = (uint8_t)(i + 1u);
    br_part[0].sound.voice_mode = 1u;                    /* MONO: one voice, the track's own */
    tick();
    br_load_preset(0u, BR_FIRST_PLAITS + 8u); ticks(20);

    /* 1. A note whose off is lost, then silence, then the same note struck and let go. */
    midi(0x90u, 60u, 100u); ticks(20);
    assert(held(0));
    assert(es_silence_for_save());                       /* what SILENCE and the SAVE button do */
    ticks(20);
    assert(!held(0) && br_engine_quiet());
    midi(0x90u, 60u, 100u); ticks(20);
    assert(held(0));
    midi(0x80u, 60u, 0u); ticks(20);
    if (held(0)) { fprintf(stderr, "FAIL: after silence, the same note struck again does not end on its note-off\n"); return 1; }
    printf("silence forgets lost note-offs: a new strike ends on its own note-off\n");
    ticks(400);

    lost_after_changes();
    quiet_silence();
    rapid_restrikes();
    staggered_releases();
    mass_release();
    guarded_key_release();
    loaded_transport();
#if BR_CAP_DIN_MIDI
    uart_midi_init();
    br_part[1].sound.voice_mode = 2u; br_load_preset(1u, BR_FIRST_PLAITS + 8u); ticks(20);
    /* Running status, a fragmented message and a realtime byte interleaved with it. */
    WIRE(0xFE, 0x91, 60); ticks(1);
    assert(um.got && !br_live_count[1]);
    WIRE(0xF8, 100, 64, 100, 67, 100);
    assert(um.pend == 2u);
    ticks(20); assert(held(1) && br_live_count[1] == 3u);
    incoming(0x91, 64, 90); incoming(0x91, 69, 90); ticks(20); /* USB overlaps a jack note */
    for (uint32_t ms = 0u; ms < 250u; ms += 50u) { WIRE(0xFE); ticks(50); }
    assert(held(1) && br_live_count[1] == 4u);
    WIRE(71); ticks(BR_MIDI_SENSING_MS + 50u);
    CHECK(br_live_count[1] == 2u && br_midi_route_held(&br_midi_routes, 2, 64) &&
          br_midi_route_held(&br_midi_routes, 2, 69), "cable loss leaves USB, even at the same pitch");
    WIRE(100, 74, 100); ticks(5);
    CHECK(!um.st && !um.got, "cable loss also forgets partial bytes and running status");
    incoming(0x81, 64, 0); incoming(0x81, 69, 0); ticks(20);
    CHECK(!br_live_count[1], "USB remains independently releasable");
    WIRE(0xFE, 0x91, 60, 100); ticks(20); assert(held(1));
    WIRE(0x81, 60, 0); ticks(40);
    CHECK(!held(1), "reconnected jack releases normally");
    ticks(BR_MIDI_SENSING_MS + 50u);
    /* No Active Sensing means no timeout. SysEx and SPP both cancel running status. */
    WIRE(0x91, 62, 100, 0xF0, 0x01, 0xF7, 70, 100); ticks(5);
    WIRE(0xF2, 0, 0, 72, 100); ticks(BR_MIDI_SENSING_MS * 3u);
    CHECK(held(1) && br_live_count[1] == 1u, "a sender with no FE never times out");
    WIRE(0x81, 62, 0); ticks(12);
    /* Hold off the foreground over both disconnect and reconnection. Only
     * the last input generation can still be sounding when the loop resumes. */
    WIRE(0xfe, 0x91, 61, 100);
    fm1_ms += BR_MIDI_SENSING_MS + 1u; wire_poll();
    WIRE(0xfe, 0x91, 63, 100); ticks(10);
    CHECK(br_live_count[1] == 1u && br_live_notes[1][0].note == 63u, "a timeout stays in wire order");
    WIRE(0x81, 63, 0); ticks(10);
    /* A channel panic from one port must not cut the other port, even
     * when both are playing the same channel and pitch. */
    incoming(0x91, 60, 100); WIRE(0x91, 60, 100); ticks(10);
    WIRE(0xb1, 123, 0); ticks(10);
    CHECK(br_live_count[1] == 1u && br_live_notes[1][0].count == 1u, "USB still owns the shared pitch");
    WIRE(0x91, 60, 100); ticks(4); incoming(0xb1, 120, 0); ticks(5);
    CHECK(br_live_count[1] == 1u && br_live_notes[1][0].count == 1u, "the jack still owns the shared pitch");
    WIRE(0x81, 60, 0); ticks(8); assert(!br_live_count[1]);
    br_mpe_set(2u); ticks(4);
    WIRE(0x92, 60, 100); ticks(6);
    CHECK(br_mpe_track_channel[1] == 3u, "jack bit never leaks into an MPE channel tag");
    incoming(0x93, 64, 100); ticks(6);
    WIRE(0xb0, 123, 0); ticks(6);
    CHECK(br_live_count[1] == 1u && br_live_notes[1][0].note == 64u, "MPE master panic is port-local");
    incoming(0x83, 64, 0); ticks(6); assert(!br_live_count[1]);
    br_mpe_set(0u);
    /* More than one DMA ring of unread data means overflow. Running status
     * and an incomplete message must not be combined with the new bytes. */
    WIRE(0x91, 64); assert(um.got);
    memset((void *)um_ring, 0x01, sizeof um_ring);
    dma_unread = UM_RING + 1u; wire_poll();
    CHECK(midi_in_overflow && !um.st && !um.got && um.drops == 1u, "UART overrun forces a fresh status");
#endif
    clock_transport();
    if (!failed) puts("lost note-off checks passed");
    return failed != 0;
}
