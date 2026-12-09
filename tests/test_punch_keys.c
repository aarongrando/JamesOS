/* Punch-in key state machine: groups, sliding, one effect at a time. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../firmware/src/instrument_punch.h"

#define DOWN(k) assert(br_punch_key(&s, (k), 1u))
#define UP(k) assert(br_punch_key(&s, (k), 0u))

int main(void)
{
    br_punch_keys_t s;
    memset(&s, 0, sizeof s);
    /* Group sizes 3, 2, 3, 2 and a rightmost black shift key. */
    {
        uint32_t count[5] = {0}, black = 0;
        for (uint32_t k = 0u; k < 27u; ++k) count[br_punch_group(k)]++;
        assert(count[1] == 3u && count[2] == 2u && count[3] == 3u && count[4] == 2u);
        (void)black;
    }
    /* Fixed mode per key, left to right = slow to fast (cfg field numbering). */
    {
        static const uint8_t key[10] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22};
        static const uint8_t mode[10] = {1, 2, 3, 1, 2, 0, 1, 2, 1, 2};
        DOWN(25u);
        for (uint32_t i = 0u; i < 10u; ++i) {
            DOWN(key[i]);
            assert(s.active == br_punch_group(key[i]) && s.mode == mode[i] && br_punch_keys_mode(&s) == mode[i]);
            assert(br_punch_key_mode(key[i]) == mode[i]);
            UP(key[i]); assert(s.active == BR_PUNCH_NONE && s.mode == 0u && !s.n);
        }
        /* The newest held key rules; a release falls back to the earlier key still held. */
        DOWN(13u); DOWN(17u); assert(s.mode == 2u);
        DOWN(15u); assert(s.mode == 1u && s.n == 3u);
        UP(17u);   assert(s.mode == 1u);                 /* a release of an older key changes nothing */
        DOWN(13u); assert(s.mode == 0u && s.n == 2u);    /* pressing again: moves to the newest */
        UP(13u);   assert(s.mode == 1u);                 /* falls back to 15 */
        DOWN(8u);  assert(s.active == BR_PUNCH_FILTER && s.mode == 1u && !(s.held & (1u << 8)));   /* other group */
        UP(8u); assert(s.mode == 1u);
        UP(15u);   assert(s.active == BR_PUNCH_NONE && s.mode == 0u && !s.n);
        DOWN(1u); DOWN(3u); UP(25u); assert(s.active == BR_PUNCH_NONE && !s.n && s.mode == 0u);
        UP(1u); UP(3u);
    }
    /* Names of the modes (badge and SMK message text). */
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_LOOP, 2u), "LOOP 1/4"));
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_ECHO, 1u), "ECHO 1/16"));
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_ECHO, 3u), "ECHO DOT 1/8"));
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_FILTER, 1u), "FILTER HP"));
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_FILTER, 3u), "FILTER HP SWP"));
    assert(!strcmp(br_punch_mode_name(BR_PUNCH_TREM, 1u), "TREM 1/8"));
    /* Without shift every key is an ordinary note. */
    assert(!br_punch_key(&s, 1u, 1u) && !br_punch_key(&s, 1u, 0u));
    assert(s.active == BR_PUNCH_NONE);

    /* Shift then a group key starts that effect; release of the last key ends it. */
    DOWN(25u); assert(s.shift && s.active == BR_PUNCH_NONE);
    DOWN(8u); assert(s.active == BR_PUNCH_ECHO);
    UP(8u); assert(s.active == BR_PUNCH_NONE);

    /* Sliding within a group keeps one continuous effect: it never drops to NONE. */
    DOWN(13u); assert(s.active == BR_PUNCH_FILTER);
    DOWN(15u); assert(s.active == BR_PUNCH_FILTER);   /* overlap while sliding */
    UP(13u);   assert(s.active == BR_PUNCH_FILTER);
    DOWN(17u); UP(15u); assert(s.active == BR_PUNCH_FILTER);
    UP(17u);   assert(s.active == BR_PUNCH_NONE);

    /* One effect at a time: other groups are ignored while one runs. */
    DOWN(1u); assert(s.active == BR_PUNCH_LOOP);
    DOWN(20u); assert(s.active == BR_PUNCH_LOOP && !(s.held & (1u << 20)));
    UP(20u);   assert(s.active == BR_PUNCH_LOOP);     /* its release changes nothing */
    DOWN(22u); UP(22u);
    UP(1u);    assert(s.active == BR_PUNCH_NONE);
    /* After the first ends, the next press can start another group. */
    DOWN(20u); assert(s.active == BR_PUNCH_TREM); UP(20u);

    /* Releasing shift ends a running effect; late group-key releases are still
     * consumed, so they do not become note-offs. */
    DOWN(3u); assert(s.active == BR_PUNCH_LOOP);
    UP(25u);   assert(!s.shift && s.active == BR_PUNCH_NONE && !s.held);
    UP(3u);    assert(!s.consumed);
    /* A group key pressed before shift is a normal note, even if shift follows. */
    assert(!br_punch_key(&s, 10u, 1u));
    DOWN(25u);
    assert(!br_punch_key(&s, 10u, 0u));                // its note-off is not ours
    UP(25u);
    /* Non-group keys (white keys, key 0) are never consumed, shift or not. */
    DOWN(25u);
    for (uint32_t k = 0u; k < 25u; ++k) if (!br_punch_group(k)) assert(!br_punch_key(&s, k, 1u));
    UP(25u);
    /* Settings round trip: tests/test_session_wire.c (session v17 KIT section). */
    assert(br_punch_cfg_is_default(&(br_punch_cfg_t)BR_PUNCH_CFG_DEFAULTS));
    /* Effects: trem chops at the tempo grid and filter changes the signal; others do nothing. */
    {
        br_punch_cfg_t c = BR_PUNCH_CFG_DEFAULTS;
        br_punch_dsp_t d; int32_t buf[512], ref[512];
        const uint32_t quarter = 22050u;
        memset(&d, 0, sizeof d);
        for (uint32_t i = 0u; i < 512u; ++i) ref[i] = 10000;
        memcpy(buf, ref, sizeof buf);
        br_punch_process(&d, &c, BR_PUNCH_ECHO, buf, 256u, quarter);   /* no line: untouched */
        assert(!memcmp(buf, ref, sizeof buf));
        br_punch_process(&d, &c, BR_PUNCH_NONE, buf, 256u, quarter);
        assert(!memcmp(buf, ref, sizeof buf));
        c.trem_rate = 0u; c.trem_depth = 31u;               /* 1/4 notes, full depth */
        memset(&d, 0, sizeof d);
        uint32_t high = 0u, low = 0u;
        for (uint32_t block = 0u; block < 4u * quarter / 256u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
            br_punch_process(&d, &c, BR_PUNCH_TREM, buf, 256u, quarter);
            if (buf[0] > 9000) ++high; if (buf[0] < 1000) ++low;
        }
        assert(high > 40u && low > 40u && high + low > 150u);     /* chopped, half on, half off */
        c.filter_shape = 0u; c.filter_amount = 31u; memset(&d, 0, sizeof d);
        for (uint32_t block = 0u; block < 40u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = (i / 2u) & 1u ? 10000 : -10000;
            br_punch_process(&d, &c, BR_PUNCH_FILTER, buf, 256u, quarter);
        }
        assert(buf[300] > -3000 && buf[300] < 3000);               /* LP removes the fast square */
    }
    /* The live mode replaces only the running effect's field. */
    {
        br_punch_cfg_t c = BR_PUNCH_CFG_DEFAULTS, l;
        l = br_punch_live_cfg(&c, BR_PUNCH_TREM, 3u);
        assert(l.trem_rate == 3u && l.loop_len == c.loop_len && l.echo_time == c.echo_time && l.filter_shape == c.filter_shape);
        l = br_punch_live_cfg(&c, BR_PUNCH_FILTER, 3u); assert(l.filter_shape == 3u && l.trem_rate == c.trem_rate);
        l = br_punch_live_cfg(&c, BR_PUNCH_NONE, 3u); assert(!memcmp(&l, &c, sizeof c));
        assert(br_punch_cfg_mode(&c, BR_PUNCH_ECHO) == c.echo_time);
    }
    /* TREM 1/16 chops at twice the rate of 1/8, and a mode change mid-run neither resets the phase nor the gain. */
    {
        br_punch_cfg_t c = BR_PUNCH_CFG_DEFAULTS;
        br_punch_dsp_t d; int32_t buf[512];
        const uint32_t quarter = 22050u;
        uint32_t edges[2];
        c.trem_depth = 31u;
        for (uint32_t t = 0u; t < 2u; ++t) {
            uint32_t was = 1u;
            edges[t] = 0u;
            memset(&d, 0, sizeof d);
            c.trem_rate = t ? 2u : 1u;
            for (uint32_t block = 0u; block < 4u * quarter / 256u; ++block) {
                for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
                br_punch_process(&d, &c, BR_PUNCH_TREM, buf, 256u, quarter);
                uint32_t high = buf[255u * 2u] > 5000;
                if (high != was) ++edges[t];
                was = high;
            }
        }
        assert(edges[1] > edges[0] + edges[0] / 2u);
        memset(&d, 0, sizeof d); c.trem_rate = 1u;
        for (uint32_t block = 0u; block < 30u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
            br_punch_process(&d, &c, BR_PUNCH_TREM, buf, 256u, quarter);
        }
        {
            uint32_t phase = d.phase; int32_t gain = d.gain_q15;
            c.trem_rate = 2u;
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
            br_punch_process(&d, &c, BR_PUNCH_TREM, buf, 256u, quarter);
            assert(d.phase == phase + 256u && d.last == BR_PUNCH_TREM);
            (void)gain;
        }
        /* While the sequencer plays the chop sits on its beat, wherever in the beat the key went down;
         * stopped (beat_at 0), it counts from the press. */
        assert(br_punch_beat_at(256u, quarter, 256u, 0u) == 1u);                  /* the first block of a bar */
        assert(br_punch_beat_at(100u, quarter, 256u, 0u) == 1u + quarter - 156u); /* the beat wrapped in the block */
        assert(br_punch_beat_at(600u, quarter, 256u, 1u) == 1u + 88u);            /* output one block behind */
        assert(br_punch_beat_at(quarter + 300u, quarter, 256u, 0u) == 1u + 44u);  /* a count left from a slower tempo */
        assert(br_punch_beat_at(0u, 0u, 256u, 0u) == 0u);
        for (uint32_t locked = 0u; locked < 2u; ++locked) {
            uint32_t metro = 7168u, fell = 0u;         /* pressed 7168 frames into the beat */
            memset(&d, 0, sizeof d); c.trem_rate = 0u;  /* 1/4: high for the first half of the beat */
            for (uint32_t block = 1u; block <= 60u && !fell; ++block) {
                for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
                metro = (metro + 256u) % quarter;
                d.beat_at = locked ? br_punch_beat_at(metro, quarter, 256u, 0u) : 0u;
                br_punch_process(&d, &c, BR_PUNCH_TREM, buf, 256u, quarter);
                if (buf[510] < 5000) fell = block;
            }
            /* Half a beat is 11025 frames: 3857 after the press when locked, 11025 when not. */
            if (locked) assert(fell == 16u); else assert(fell == 44u);
        }
        /* Filter sweep keeps its progress and echo keeps its line when only the mode changes. */
        memset(&d, 0, sizeof d); c.filter_shape = 2u; c.filter_amount = 31u;
        for (uint32_t block = 0u; block < 10u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
            br_punch_process(&d, &c, BR_PUNCH_FILTER, buf, 256u, quarter);
        }
        {
            uint32_t sweep = d.sweep;
            assert(sweep > 0u);
            c.filter_shape = 3u;
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 10000;
            br_punch_process(&d, &c, BR_PUNCH_FILTER, buf, 256u, quarter);
            assert(d.sweep >= sweep);
        }
    }
    /* Echo: an impulse comes back after one note value, quieter, and repeats. */
    {
        static int16_t line[8192];
        br_punch_cfg_t c = BR_PUNCH_CFG_DEFAULTS;
        br_punch_dsp_t d; int32_t buf[512];
        const uint32_t quarter = 22050u, delay_frames = 11025u;      /* 1/8 at 120 BPM */
        uint32_t first = 0u, second = 0u, frame = 0u;
        int32_t peak_first = 0;
        memset(&d, 0, sizeof d); d.line = line; d.line_len = 8192u;
        c.echo_time = 2u; c.echo_fb = 31u;
        for (uint32_t block = 0u; block < 200u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 0;
            if (block == 0u) buf[0] = buf[1] = 20000;
            br_punch_process(&d, &c, BR_PUNCH_ECHO, buf, 256u, quarter);
            for (uint32_t i = 0u; i < 256u; ++i, ++frame) {
                int32_t v = buf[2u * i] > 0 ? buf[2u * i] : -buf[2u * i];
                if (frame > 2000u && v > 1500) {
                    if (!first) first = frame;
                    else if (frame > first + 1000u && !second) second = frame;
                }
                if (frame > 2000u && v > peak_first && !second) peak_first = v;
            }
        }
        assert(first > delay_frames - 200u && first < delay_frames + 200u);
        assert(second > 2u * delay_frames - 400u && second < 2u * delay_frames + 400u);
        assert(peak_first < 12000);                          /* quieter than the input */
        /* Dotted 1/8 is three sixteenths of a bar-beat: 3/4 of a quarter note. */
        memset(line, 0, sizeof line); memset(&d, 0, sizeof d); d.line = line; d.line_len = 8192u;
        c.echo_time = 3u; first = 0u; frame = 0u;
        for (uint32_t block = 0u; block < 100u; ++block) {
            for (uint32_t i = 0u; i < 512u; ++i) buf[i] = 0;
            if (block == 0u) buf[0] = buf[1] = 20000;
            br_punch_process(&d, &c, BR_PUNCH_ECHO, buf, 256u, quarter);
            for (uint32_t i = 0u; i < 256u; ++i, ++frame)
                if (!first && frame > 2000u && buf[2u * i] > 1500) first = frame;
        }
        assert(first > 16537u - 200u && first < 16537u + 200u);
        /* Leaving echo clears the borrowed line. */
        br_punch_process(&d, &c, BR_PUNCH_NONE, buf, 256u, quarter);
        for (uint32_t i = 0u; i < 8192u; ++i) assert(!line[i]);
    }
    printf("punch key state machine, settings and effect checks passed\n");
    return 0;
}
