/* Sequencer, arp and drum notes plus MIDI clock and transport reach the timed
 * MIDI output through the actual audio render loop. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

#define TICKS_PER_BLOCK fm1_midi_out_frame_ticks(BR_BLOCK, FM1_MIDI_OUT_TICKS_PER_FRAME_Q8(24000000u, FS))
typedef struct { uint8_t status, d1, d2; uint32_t due; } out_t;
static out_t out[4096];
static uint32_t out_n, block_index;
static uint32_t late_allowed;                     /* set while events held back by a full ring come out */

/* One block as the audio interrupt renders it; everything queued is collected with its due tick. */
static void render(uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) {
        int32_t audio[BR_BLOCK * 2u] = {0};
        fm1_midi_out_block_start(&br_midi_out_schedule, block_index++ * TICKS_PER_BLOCK);
        assert(app_audio(audio, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
        while (fm1_midi_out_pending(&br_midi_out_schedule)) {
            uint32_t r = br_midi_out_schedule.read, pkt;
            uint32_t due = br_midi_out_schedule.event[r % FM1_MIDI_OUT_SLOTS].due;
            assert(fm1_midi_out_pop(&br_midi_out_schedule, due, &pkt) && out_n < 4096u);
            assert(!out_n || (int32_t)(due - out[out_n - 1u].due) >= 0);   /* in time order */
            /* never due before the block that made it has been rendered (one block after its start) */
            assert(late_allowed || (int32_t)(due - block_index * TICKS_PER_BLOCK) >= 0);
            out[out_n].status = (uint8_t)(pkt >> 8); out[out_n].d1 = (uint8_t)(pkt >> 16);
            out[out_n].d2 = (uint8_t)(pkt >> 24); out[out_n].due = due; ++out_n;
        }
    }
}
/* Blocks rendered while nothing takes the output. */
static void render_unread(uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) {
        int32_t audio[BR_BLOCK * 2u] = {0};
        fm1_midi_out_block_start(&br_midi_out_schedule, block_index++ * TICKS_PER_BLOCK);
        assert(app_audio(audio, BR_BLOCK) == FM1_AUDIO_RENDER_OK);
    }
}
static uint32_t count(uint32_t status)
{
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < out_n; ++i) n += out[i].status == status;
    return n;
}
static void setup(void)
{
    br_app_init(); fm1_ms = 1000u; out_n = 0u;
    br_playing = 0u; br_midi_clock_out = br_midi_clock_enabled = 0u;
    for (uint32_t i = 0u; i < 7u; ++i) br_midi_channel_set(i, (uint8_t)(i + 1u));
    br_load_preset(0u, BR_FIRST_PLAITS);
    br_part[0].length = 4u; br_part[0].division = 1u; br_swing = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) {
        br_part[0].step[i] = BR_NOTE_STEP(60u + i, 100u);
        br_seq_synth_velocity[0][i] = 255u;
        br_seq_synth_length[0][i] = 8u;
        br_seq_synth_condition[0][i] = 0u;
        br_seq_synth_micro[0][i] = 0;
    }
    render(2u); out_n = 0u;
}
int main(void)
{
    uint32_t i, on, pulses, step_frames, blocks;
    {   /* The sender's test: nothing waiting, waiting but not yet due, due. */
        fm1_midi_out_schedule_t s; memset(&s, 0, sizeof s);
        assert(!fm1_midi_out_due(&s, 0u));
        assert(fm1_midi_out_push(&s, 0x0F8Fu, 1000u));
        assert(!fm1_midi_out_due(&s, 999u) && fm1_midi_out_due(&s, 1000u) && fm1_midi_out_due(&s, 5000u));
        assert(!fm1_midi_out_due(&s, 0xFFFFFF00u));          /* the tick counter wraps: that is before */
    }
    /* Stopped and with the clock output off: silence. */
    setup(); render(40u); assert(!out_n);

    /* A bar of four steps on track 1, channel 1: every note on has its note off, on the same channel. */
    setup(); step_frames = br_step_base_duration(0u);
    blocks = (4u * step_frames) / BR_BLOCK;
    br_playing = 1u; render(blocks);
    on = 0u;
    for (i = 0u; i < out_n; ++i) {
        assert(out[i].status == 0x90u || out[i].status == 0x80u);
        if (out[i].status == 0x90u) {
            assert(out[i].d1 == 60u + (on & 3u) && out[i].d2 == 100u);
            ++on;
        } else assert(on && out[i].d1 == 60u + ((on - 1u) & 3u));
    }
    assert(on >= 4u && count(0x80u) >= on - 1u);
    /* The second step's note is due one step after the first, not at a block edge. */
    {
        uint32_t first = 0u, second = 0u, seen = 0u;
        for (i = 0u; i < out_n && seen < 2u; ++i) if (out[i].status == 0x90u) {
            if (!seen) first = out[i].due; else second = out[i].due;
            ++seen;
        }
        uint32_t expect = fm1_midi_out_frame_ticks(step_frames % BR_BLOCK, FM1_MIDI_OUT_TICKS_PER_FRAME_Q8(24000000u, FS)) +
            (step_frames / BR_BLOCK) * TICKS_PER_BLOCK;
        assert(seen == 2u && second - first + 2u >= expect && second - first <= expect + 2u);
    }
    /* STOP ends the sounding note. */
    out_n = 0u; br_playing = 0u; render(2u);
    assert(count(0x90u) + 1u >= count(0x80u) && count(0x90u) <= count(0x80u));

    /* A chord step sends all its notes on the track's channel, and ends all of them. */
    setup(); br_part[0].step[0] = BR_NOTE_STEP(60u, 100u) | 4u | 7u << 5 | 11u << 10;   /* C E G B */
    br_playing = 1u; render(2u);
    assert(count(0x90u) == 4u && !count(0x80u));
    {
        uint32_t seen = 0u;
        for (i = 0u; i < out_n; ++i) if (out[i].status == 0x90u)
            seen |= 1u << (out[i].d1 - 60u);
        assert(seen == (1u | 1u << 4 | 1u << 7 | 1u << 11));
    }
    out_n = 0u; br_playing = 0u; render(2u);
    assert(count(0x80u) == 4u);

    /* The track's channel is the output channel; OFF sends nothing. */
    setup(); br_midi_channel_set(0u, 5u); br_playing = 1u; render(blocks);
    assert(count(0x94u) >= 4u && !count(0x90u));
    setup(); br_midi_channel_set(0u, 0u); br_playing = 1u; render(blocks);
    assert(!out_n);

    /* A note sent before its channel changes is ended on the channel it went out on. */
    setup(); br_playing = 1u; render(2u);
    assert(count(0x90u) == 1u && !count(0x80u));
    br_midi_channel_set(0u, 7u); render(blocks);
    assert(count(0x80u) >= 1u && count(0x96u) >= 3u && count(0x86u) + 1u >= count(0x96u));

    /* Drum lanes send on their own channels, each hit with its note off. */
    setup(); br_midi_channel_set(0u, 0u);
    assert(br_is_kit(br_part[BR_DRUM_PART].sound.preset));
    br_part[BR_DRUM_PART].length = 4u; br_part[BR_DRUM_PART].division = 1u;
    for (i = 0u; i < 4u; ++i) br_part[BR_DRUM_PART].step[i] = 0u;
    br_part[BR_DRUM_PART].step[0] = 1u << 1;                    /* lane 2 only */
    br_seq_kit_velocity[0][1] = 90u; br_seq_kit_condition[0][1] = 0u; br_seq_kit_retrig[0][1] = 0u;
    assert(BR_STEP_HIT(br_part[BR_DRUM_PART].step[0]) == 2u);
    br_midi_channel_set(4u, 10u); br_playing = 1u; render(blocks / 2u);
    assert(count(0x99u) == 1u && count(0x89u) == 1u && out_n == 2u);
    assert(out[0].status == 0x99u && out[0].d1 == br_drum_lane_note(1u) && out[0].d2 == 90u);

    /* The arp's notes go out from the renderer; the held key itself sends nothing more. */
    setup(); for (i = 0u; i < 4u; ++i) br_part[0].step[i] = 0u;
    br_ui.page = BR_PAGE_HOME; br_ui.part = 0u; br_hold_on = 0u; br_arp_on = 1u;
    br_key_down(0u, 1); render(blocks);
    assert(count(0x90u) >= 2u && count(0x80u) + 1u >= count(0x90u));
    br_key_up(0u); render(blocks);
    assert(count(0x80u) == count(0x90u));
    br_arp_on = 0u;

    /* The engine is rebuilt (SAVE, LOAD, the silencing) while an arp note sounds on the other gear: the
     * arpeggiator forgets the note, so its note-off is owed and goes out with the next block. */
    setup(); for (i = 0u; i < 4u; ++i) br_part[0].step[i] = 0u;
    br_ui.page = BR_PAGE_HOME; br_ui.part = 0u; br_hold_on = 0u; br_arp_on = 1u;
    br_key_down(0u, 1);
    for (i = 0u; i < blocks && count(0x90u) == count(0x80u); ++i) render(1u);
    assert(count(0x90u) == count(0x80u) + 1u);
    memset(br_ui.held_note, 0, sizeof br_ui.held_note); memset(br_ui.held_arp, 0, sizeof br_ui.held_arp);
    memset(br_arp_keys, 0, sizeof br_arp_keys);
    br_engine_init(); br_fx_init();
    i = count(0x90u); render(4u);
    assert(count(0x90u) == i && count(0x80u) == i);
    br_arp_on = 0u;

    /* Clock out: 24 pulses a beat while stopped, START then its pulse, STOP on stop. */
    setup(); br_midi_channel_set(0u, 0u); br_midi_clock_out = 1u;
    render(1u); out_n = 0u;
    blocks = (4u * br_tempo_quarter_frames()) / BR_BLOCK;
    render(blocks); pulses = count(0xF8u);
    assert(out_n == pulses && pulses >= 95u && pulses <= 96u);
    for (i = 1u; i < out_n; ++i) {                              /* evenly spaced, finer than a block */
        uint32_t gap = out[i].due - out[i - 1u].due;
        uint32_t expect = (uint32_t)((uint64_t)br_tempo_quarter_frames() * 24000000u / FS / 24u);
        assert(gap + 600u >= expect && gap <= expect + 600u);  /* within one frame (544 ticks) */
    }
    out_n = 0u; br_playing = 1u; render(blocks);
    assert(out[0].status == 0xFAu && out[1].status == 0xF8u && out[0].due == out[1].due);
    assert(count(0xFAu) == 1u && count(0xF8u) >= 96u && count(0xF8u) <= 97u && !count(0xFCu));
    out_n = 0u; br_playing = 0u; render(1u);
    assert(count(0xFCu) == 1u);
    /* Turning the output off while playing tells the other gear to stop; following a clock sends none. */
    br_playing = 1u; render(2u); out_n = 0u; br_midi_clock_out = 0u; render(4u);
    assert(out_n == 1u && out[0].status == 0xFCu);
    br_playing = 0u; render(1u); out_n = 0u;
    br_midi_clock_out = 1u; br_midi_clock_enabled = 1u; render(8u); assert(!out_n);
    br_midi_clock_enabled = 0u;

    /* TEMPO's CLOCK SOURCE (owner, 7 Dec 2026): OFF, CLOCK (the tempo only), CLOCK/PLAY (tempo, START and
     * STOP) or SEND (sends them over USB), saved with the project. */
    {
        br_session_t s;
        br_control_t c;
        uint32_t row = br_v17_wire_at(BR_V17_ROW(G, midi_clock_in), 0u, 0u);
        uint32_t bit = br_v17_wire_at(BR_V17_ROW(T, route_enabled), 0u, 5u);
        static const char *const text[4] = {"OFF", "CLOCK", "CLK/PLAY", "SEND"};
        static const uint8_t follow[4] = {0u, 1u, 1u, 0u}, hand[4] = {0u, 1u, 0u, 0u}, send[4] = {0u, 0u, 0u, 1u};
        static const uint8_t saved_row[4] = {0u, 1u, 1u, 0u}, saved_bits[4] = {0u, 0x40u, 0u, 0x20u};
        br_session_t each[4];
        br_app_init(); fm1_ms = 9000u; br_midi_clock_out = br_midi_clock_enabled = br_midi_clock_hand = 0u;
        br_ui.page = BR_PAGE_MIX; br_ui.screen[BR_PAGE_MIX] = 2u;
        c = br_control(2u); assert(!strcmp(c.label, "CLOCK SOURCE") && !strcmp(c.text, "OFF") && c.high == 3);
        assert(BR_V17_CLOCK_SEND_BIT == 39u && BR_V17_CLOCK_HAND_BIT == 40u);
        for (i = 0u; i < 4u; ++i) {
            if (i) { fm1_ms += 1000u; br_control_turn(2u, 1); }
            c = br_control(2u);
            assert(!strcmp(c.text, text[i]) && c.value == (int32_t)i);
            assert(br_midi_clock_enabled == follow[i] && br_midi_clock_hand == hand[i] && br_midi_clock_out == send[i]);
            /* saved as 1.0 reads it: the row 0 or 1, SEND and CLOCK in their bits of track 1 */
            assert(br_capture(&each[i]) && br_session_valid(&each[i]));
            assert(each[i].b[row] == saved_row[i] && (each[i].b[bit] & 0x60u) == saved_bits[i]);
        }
        fm1_ms += 1000u; br_control_turn(2u, 1); assert(br_control(2u).value == 3);   /* SEND is the last */
        for (i = 0u; i < 4u; ++i) {   /* each loads back as it was saved, whatever was on before */
            br_midi_clock_enabled = (uint8_t)!follow[i]; br_midi_clock_hand = (uint8_t)!hand[i]; br_midi_clock_out = (uint8_t)!send[i];
            assert(br_restore(&each[i]));
            assert(br_midi_clock_enabled == follow[i] && br_midi_clock_hand == hand[i] && br_midi_clock_out == send[i]);
            assert(br_capture(&s) && !memcmp(&s, &each[i], sizeof s));
        }
        {   /* a record of a 1.1 build up to 3575 (the row at 2, no bit) still loads as SEND, and is saved the new way;
             * a record of 1.0 or of a 1.1 build up to 3576 with the row at 1 loads as CLOCK/PLAY */
            br_session_t old = each[3];
            old.b[row] = 2u; old.b[bit] &= (uint8_t)~0x60u;
            br_midi_clock_out = 0u;
            assert(br_restore(&old) && br_midi_clock_out == 1u && !br_midi_clock_enabled && !br_midi_clock_hand);
            assert(br_capture(&old) && !memcmp(&old, &each[3], sizeof s));
            old = each[1]; old.b[bit] &= (uint8_t)~0x40u;
            assert(br_restore(&old) && br_midi_clock_enabled && !br_midi_clock_hand && !br_midi_clock_out);
        }
        fm1_ms += 1000u; br_control_turn(2u, -9);
        assert(!br_midi_clock_enabled && !br_midi_clock_hand && !br_midi_clock_out);
    }

    /* Nothing reads the output for a while (the ring and the block list fill): events are left out and
     * counted, but every note-on that went out gets its note-off, START gets its STOP, and what was
     * waiting comes out in time order. */
    setup(); br_midi_clock_out = 1u; br_bpm = 300u;
    for (i = 0u; i < 4u; ++i) br_part[0].step[i] = BR_NOTE_STEP(60u + i, 100u) | 4u | 7u << 5 | 11u << 10;
    br_midi_out_dropped = 0u;
    br_playing = 1u; render_unread(3000u);
    assert(br_midi_out_dropped && br_midi_out_block_count >= BR_MIDI_OUT_BLOCK_EVENTS - BR_MIDI_OUT_KEEP_FREE);
    assert(!fm1_midi_out_push(&br_midi_out_schedule, 0u, 0u));           /* the ring is full */
    br_playing = 0u; render_unread(4u);
    out_n = 0u; br_midi_clock_out = 0u; late_allowed = 1u; render(200u); late_allowed = 0u;
    {
        static uint8_t sounding[128];
        for (i = 0u; i < out_n; ++i) {
            if (out[i].status == 0x90u) { assert(!sounding[out[i].d1]); sounding[out[i].d1] = 1u; }
            else if (out[i].status == 0x80u) { assert(sounding[out[i].d1]); sounding[out[i].d1] = 0u; }
        }
        for (i = 0u; i < 128u; ++i) assert(!sounding[i]);
        assert(count(0x90u) && count(0xFAu) == 1u && count(0xFCu) == 1u && !br_midi_out_owed);
        assert(!br_midi_out_block_count && !fm1_midi_out_pending(&br_midi_out_schedule));
    }
    puts("MIDI sequencer, arp, drum, clock and transport output passed");
    return 0;
}
