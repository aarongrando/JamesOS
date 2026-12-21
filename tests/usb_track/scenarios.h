/* SPDX-License-Identifier: GPL-3.0-only */
/* Exercise the candidate against the real tap over the original 1,024-frame
 * FIFO. Arrival times are synthetic. */
static void generate(unsigned t, unsigned dry, unsigned silent)
{
    unsigned p = br_usb_track.source - 1;
    ++br_fx_block_seq;
    br_fx_track_silent_seq[p] = silent ? br_fx_block_seq : br_fx_block_seq - 1;
    for (unsigned i = 0; i < BR_BLOCK; ++i) {
        int x = (int)((t * 31337 + i * 251) % 114497) - 57179;
        bus[p][i] = silent ? 0 : 4 * x - 3;
        br_fx_track_stereo[p][i][0] = dry || silent ? -121212 : x;
        br_fx_track_stereo[p][i][1] = dry || silent ? 343434 : 8193 - x;
    }
    snapshot_before_mix(bus, BR_BLOCK, dry);
    br_usb_track_publish(bus, dry);
}

static void timed(void)
{
    int32_t out[2 * BR_BLOCK] = {0};
    unsigned cases = 0;
    for (unsigned rate = 44100; rate <= 48000; rate += 3900)
    for (int ppm = -500; ppm <= 500; ppm += 500)
    for (unsigned jitter = 0; jitter <= 4000; jitter += 4000)
    for (unsigned hole = 0; hole <= 8; hole += 2) {
        unsigned packet = 1;
        source_init(rate);
        for (unsigned t = 0; t < 1600; ++t) {
            begin(1 + cases % 4);
            generate(t, t & 1u, t % 29 == 0);
            uint64_t done = (uint64_t)t * BR_BLOCK * 1000000000000ULL /
                ((uint64_t)44100 * (1000000 + ppm)) + 1000 + ((t & 1u) ? jitter : 0);
            while (packet * 1000u <= done) {
                unsigned ms = packet++ % 1000u;
                if (ms < 500 || ms >= 500 + hole) drain();
            }
            platform_audio_block_done(out, BR_BLOCK);
            assert(!uac.overruns && !uac.underruns);
        }
        ++cases;
    }
    printf("timed %u cases, %u blocks, %u packets, fill %u..%u, %u underruns, %u overruns\n",
           cases, tap_count, packets, min_fill, max_fill, uac.underruns, uac.overruns);
}

static void switches(void)
{
    int32_t out[2 * BR_BLOCK];
    for (unsigned i = 0; i < 2 * BR_BLOCK; ++i) out[i] = -14350;
    for (unsigned rate = 44100; rate <= 48000; rate += 3900) {
        source_init(rate);
        begin(1);
        generate(5, 0, 0);
        platform_audio_block_done(out, BR_BLOCK);
        assert(uac.go && ua_w - ua_r > UA_PRIME);
        uac.last = 0xffff0001u;
        br_usb_track.request = 2;
        assert(br_usb_track.source == 1);
        /* Discard the queued prior source and prime a silent, stale track. */
        begin(2);
        assert(!uac.last && ua_w - ua_r == UA_PRIME);
        generate(6, 0, 1);
        platform_audio_block_done(out, BR_BLOCK);
        for (unsigned i = 0; i < ua_w - ua_r; ++i)
            assert(!ua_ring[(ua_r + i) & (UA_N - 1u)]);
        /* A rate change during a render prevents the consumer reading
         * the old format. The next render primes a clean new stream. */
        begin(3);
        generate(7, 1, 0);
        uac_rate_set(rate == 44100 ? 48000 : 44100);
        platform_audio_block_done(out, BR_BLOCK);
        assert(!uac.go);
        unsigned count = uac_packet(ep4tx);
        for (unsigned i = 0; i < count; ++i) assert(!ep4tx[i]);
        begin(3);
        assert(uac.go && uac.ring48 == uac.r48);
        /* No FX finish (e.g. startup). Never substitute the master. */
        platform_audio_block_done(out, BR_BLOCK);
        for (unsigned i = 0; i < ua_w - ua_r; ++i)
            assert(!ua_ring[(ua_r + i) & (UA_N - 1u)]);
        /* No recorder means no borrowed view and no publication. */
        uac_stream(0);
        begin(4);
        assert(!br_usb_track.source);
        uint32_t w = ua_w;
        platform_audio_block_done(out, BR_BLOCK);
        assert(!uac.feed && ua_w == w);
    }
    /* The actual half wrapper refuses an owned buffer before clear or tap. */
    br_engine_pipeline_test_uncontained_fault_latch();
    unsigned old = tap_count;
    out[0] = 222;
    assert(platform_audio_render_half(out, BR_BLOCK) == FM1_AUDIO_RENDER_UNCONTAINED);
    assert(old == tap_count && out[0] == 222);
    puts("switch, rate, startup, recorder off and ownership cases passed");
}

#define CHECK assert
#include "client.inc"
#undef CHECK

static void controls(void)
{
    static const char *const names[] = {"MASTER", "FULL", "TRACK 1", "TRACK 2", "TRACK 3", "KIT"};
    br_session_t saved, temporary;
    assert(host_init_resources());
    br_app_init();
    br_ui.page = BR_PAGE_MIX; br_ui.screen[BR_PAGE_MIX] = 2u;
    fm1_ms = 8000u;
    assert(!strcmp(br_header_title(), "TEMPO"));
    for (unsigned mode = 0; mode < 2; ++mode) {
        br_control_turn(3u, (int32_t)mode - br_control(3u).value);
        assert(fm1_usb_audio_full == mode && !br_usb_track.request && br_capture(&saved));
        for (int choice = 2; choice <= 5; ++choice) {
            uint32_t part = br_part[br_ui.part].revision, master = br_master.revision;
            fm1_ms += 500;
            br_control_turn(3u, choice - br_control(3u).value);
            br_control_t c = br_control(3u);
            assert(c.low == 0 && c.high == 5 && c.value == choice);
            assert(!strcmp(c.label, "USB AUDIO") && !strcmp(c.text, names[choice]));
            assert(br_usb_track.request == choice - 1 && fm1_usb_audio_full == mode);
            assert(part == br_part[br_ui.part].revision && master == br_master.revision);
            br_ui.redraw = 1u;
            br_draw();
            assert(br_capture(&temporary) && !memcmp(&saved, &temporary, sizeof saved));
        }
        br_control_turn(3u, 1);
        assert(br_usb_track.request == 4);
        assert(br_restore(&saved) && !br_usb_track.request);
        assert(br_control(3u).value == mode && !strcmp(br_control(3u).text, names[mode]));
        br_control_turn(3u, 20);
        assert(br_usb_track.request == 4);
        br_control_turn(3u, (int32_t)mode - 5);
        assert(!br_usb_track.request && fm1_usb_audio_full == mode);
    }
    /* Select each part remotely from a different page. Reading the live
     * range first distinguishes the instrument from the two-choice build. */
    br_ui.page = BR_PAGE_HOME;
    assert(knob_get(0, 0, BR_PAGE_MIX, 2, 3) == JCP_OK);
    assert(!strcmp(label(), "USB AUDIO") && r32(reply+5) == 0 && r32(reply+9) == 5);
    for (int i = 0; i <= 5; ++i) {
        assert(knob_set(0, 0, BR_PAGE_MIX, 2, 3, i) == JCP_OK && r32(reply+5) == i);
        assert(knob_get(0, 0, BR_PAGE_MIX, 2, 3) == JCP_OK && r32(reply+1) == i);
        assert(!strcmp(value_text(), names[i]) && br_ui.page == BR_PAGE_HOME);
        assert(br_usb_track.request == (i > 1 ? i - 1 : 0));
    }
    assert(knob_set(0, 0, BR_PAGE_MIX, 2, 3, 0) == JCP_OK && !br_usb_track.request);
    puts("TEMPO USB AUDIO labels, bounds, session identity, reload and JCP wire passed");
}
