/* Functional checks for the opt-in shared delay: mixed sends, once-per-block,
 * tails and reset, shared return routing, and reservation of the global ring. */
#define DINGHY_HOST 1
#define BR_FX_GLOBAL_DELAY 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void impulse_run(int32_t *capture, uint32_t varying, uint32_t enable_at, uint32_t disable_at)
{
    static const uint32_t sizes[] = {1u, 7u, 63u, 3u, 128u, 2u, 33u};
    uint32_t elapsed = 0u, b = 0u, first = 1u;
    br_fx_init();
    memset(&br_gd_controls, 0, sizeof br_gd_controls);
    br_gd_controls.delay_amount = 127u; br_gd_controls.delay_time = 64u;
    while (elapsed < 2048u) {
        uint32_t n = varying ? sizes[b++ % (sizeof sizes / sizeof sizes[0])] : 64u;
        if (n > 2048u - elapsed) n = 2048u - elapsed;
        if (elapsed < enable_at && elapsed + n > enable_at) n = enable_at - elapsed;
        if (elapsed < disable_at && elapsed + n > disable_at) n = disable_at - elapsed;
        for (uint32_t p = 0u; p < BR_PARTS; ++p) br_effective_sound[p].delay = 0u;
        br_effective_sound[0].delay = elapsed >= enable_at && elapsed < disable_at ? 127u : 0u;
        br_fx_job_n = n; ++br_fx_block_seq; br_gr_plan();
        for (uint32_t i = 0u; i < n; ++i) {
            uint32_t at = (br_gd_block_cursor + i) % (2u * BR_BLOCK);
            if (elapsed + i == enable_at + 63u) { br_gd_send[0][at] = 12000; br_gd_have[0] = 1u; }
        }
        if (br_gd_run) {
            if (first) {
                fprintf(stderr, "partition=%u first_active_frame=%u size=%u phase=%u history_pos=%u cursor=%u\n",
                        varying, elapsed, n, br_gd_state.delay_rate2_phase,
                        br_gd_state.delay_rate2_history_pos, br_gd_block_cursor);
                first = 0u;
            }
            br_gd_job(n);
        }
        for (uint32_t i = 0u; i < n; ++i)
            capture[elapsed + i] = br_gd_out_seq == br_fx_block_seq ?
                br_gr_send[br_gr_cur ^ 1u][BR_GR_WET_L_ROW][i] : 0;
        elapsed += n;
    }
}

/* Cover every remainder of /127 at both ends of the clipped range. */
static void check_send_gain(void)
{
    for (int32_t level = 0; level <= 127; ++level) {
        uint32_t gain = br_fx_send_gain(level);
        for (int32_t i = 0; i <= 127; ++i) {
            int32_t x = 16000000 - i;
            assert(br_fx_send_scale(i, gain) == i * level / 127);
            assert(br_fx_send_scale(-i, gain) == -i * level / 127);
            assert(br_fx_send_scale(x, gain) == x * level / 127);
            assert(br_fx_send_scale(-x, gain) == -x * level / 127);
        }
        assert(br_fx_send_scale(INT32_MAX, gain) == 16000000 * level / 127);
        assert(br_fx_send_scale(INT32_MIN, gain) == -16000000 * level / 127);
    }
}

/* Compare the staged job with the scalar emitter, including history clears,
 * the tail clock, both send destinations and the core-owned ring wrap. */
static void check_track_sends(void)
{
    static const uint32_t tails[] = {0, 1, 11, BR_BLOCK - 1, FS / 4, FS / 2};
    int32_t input[BR_BLOCK];
    br_fx_init();
    for (uint32_t wrap = 0; wrap < 2u; ++wrap)
    for (uint32_t t = 0; t < sizeof tails / sizeof tails[0]; ++t)
    for (uint32_t mode = 0; mode < 128; ++mode) {
        uint32_t core = mode & 1u, pan = mode & 2u ? 29u : 64u;
        uint32_t n = t == 1u ? 37u : BR_BLOCK;
        br_sound_t s = {.delay = mode & 4u ? 69u : 0u, .reverb = mode & 8u ? 81u : 0u, .pan = pan};
        br_fx_config_t cfg = {.mod_engine = (mode >> 1) % BR_MOD_COUNT,
                              .mod_depth = 48, .mod_rate = 40, .mod_mix = mode & 16u ? 75u : 0u};
        br_fx_track_t ref = {.tail_samples = tails[t], .tail_storage = 1u,
                             .previous_mod_mix = mode & 32u ? 75u : 0u, .mod_rate2_phase = 2u};
        br_fx_controls_t *c = &br_fx_controls[0];
        uint32_t enabled = br_fx_any_enabled(&s, &cfg);
        br_effective_sound[0] = s;
        br_effective_fx[0] = cfg;
        br_fx_prepare_track_controls(0, &s, &cfg, c, 120);
        c->delay_width_q15 = mode & 64u ? 32766u : 0u;
        br_fx_track[0] = ref;
        memset(br_mod_line, 0x35, sizeof br_mod_line);
        memset(br_gd_send, 0, sizeof br_gd_send);
        memset(br_gr_send, 0x51, sizeof br_gr_send);
        br_gd_block_cursor = wrap ? 2u * BR_BLOCK - 13u : BR_BLOCK;
        for (uint32_t i = 0; i < n; ++i)
            input[i] = i < 13u && (mode & 64u) ? 0 : (int32_t)((i * 7919u + 13u) % 54001u) - 27000;
        assert(br_fx_process_track_job_staged(0, input, n, enabled, pan, core));
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t at = (br_gd_block_cursor + i) % (2u * BR_BLOCK);
            int32_t x = input[i];
            if (!enabled && !ref.tail_samples) {
                br_fx_stage_dry_sample(1, i, core, pan, c->pan_left_q15, c->pan_right_q15, x);
                continue;
            }
            uint32_t clear = !ref.tail_samples && ref.tail_storage && x && enabled;
            uint32_t falling = ref.previous_mod_mix && !cfg.mod_mix;
            if (clear || falling) br_fx_stage_clear_memories(1, &ref, clear, 0, 0, falling);
            if (!enabled && falling) ref.tail_samples = 0;
            br_fx_stage_mod_block(&ref, 1, i, core, input + i, 1, c, &x);
            assert(br_gd_send[core][at] == x * (int32_t)c->delay_amount / 127);
            assert(!br_gd_send[1u - core][at]);
            if (c->reverb_wet)
                assert(br_gr_send[br_gr_cur][0][i] == x * (int32_t)c->reverb_wet / 127);
            uint32_t tail = ref.tail_samples;
            br_fx_stage_emit_frame(1, i, 0, core, pan, &ref, &s, &cfg, c,
                                   input[i], x, x, 0, 0, 0, 0, &tail);
        }
        assert(!memcmp(br_fx_track_stereo[0], br_fx_track_stereo[1], n * sizeof br_fx_track_stereo[0][0]));
        assert(!memcmp(&ref, &br_fx_track[0], sizeof ref));
        assert(!memcmp(br_mod_line[0], br_mod_line[1], sizeof br_mod_line[0]));
    }
}

#if BR_FX_JOIN_SENDS
/* A sliced track may finish exactly at the ring edge or cross it by
 * one sample. Only the delay sum accumulates. Both sends clip before
 * scaling, but the dry stereo path retains all of the input headroom. */
static void check_joined_sends(void)
{
    static const int32_t input[] = {
        INT32_MIN, -16000001, -16000000, -15999999, -127, -1, 0,
        1, 127, 15999999, 16000000, 16000001, INT32_MAX
    };
    const uint32_t n = sizeof input / sizeof input[0], base = 7u;
    const br_fx_config_t cfg = {0};
    br_fx_init();
    for (uint32_t level = 0; level <= 127u; ++level)
    for (uint32_t cross = 0; cross <= 1u; ++cross)
    for (uint32_t core = 0; core <= 1u; ++core) {
        const uint32_t wet = (level * 37u) & 127u;
        const br_sound_t sound = {.delay = level, .reverb = wet, .pan = 64u};
        const br_fx_controls_t c = {.delay_amount = level, .reverb_wet = wet};
        br_fx_track_t st = {0};
        uint32_t tail = 0;
        br_gd_block_cursor = 2u * BR_BLOCK - n - base + cross;
        br_gd_have[0] = br_gd_have[1] = 0;
        memset(br_gr_send, 0x51, sizeof br_gr_send);
        for (uint32_t i = 0; i < 2u * BR_BLOCK; ++i) {
            br_gd_send[core][i] = -123;
            br_gd_send[core ^ 1u][i] = 456;
        }
        br_fx_stage_send_block(&st, 0, base, core, 64, 0, input, input, n,
                               &sound, &cfg, &c, &tail, br_fx_track_stereo[0] + base);
        assert(br_gd_have[core] == (level != 0u) && !br_gd_have[core ^ 1u]);
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t at = (br_gd_block_cursor + base + i) % (2u * BR_BLOCK);
            int32_t x = input[i] < -16000000 ? -16000000 : input[i] > 16000000 ? 16000000 : input[i];
            assert(br_gd_send[core][at] == -123 + x * (int32_t)level / 127);
            assert(br_gd_send[core ^ 1u][at] == 456);
            assert(br_gr_send[br_gr_cur][0][base + i] == (wet ? x * (int32_t)wet / 127 : 0x51515151));
            assert(br_fx_track_stereo[0][base + i][0] == (input[i] >> 2));
            assert(br_fx_track_stereo[0][base + i][1] == (input[i] >> 2));
        }
        assert(br_gd_send[core][br_gd_block_cursor + base - 1u] == -123);
        assert(br_gd_send[core][cross] == -123);
    }
}
#endif

/* Compare the block tail clock and fade with single-sample emission.
 * A value of +/-2 is quiet. +/-3 resets the clock before that sample. */
static void check_mod_tail(void)
{
    const uint32_t lengths[] = {0, 1, 37, BR_BLOCK};
    const br_sound_t s = {0};
    const br_fx_config_t cfg = {.mod_mix = 75};
    const br_fx_controls_t c = {.reverb_wet = 81};
    int32_t in[BR_BLOCK], mod[BR_BLOCK];
    for (uint32_t l = 0; l < sizeof lengths / sizeof *lengths; ++l) {
        uint32_t n = lengths[l];
        const uint32_t tails[] = {0, 1, FS / 4u + n - 2u, FS / 4u + n - 1u,
                                  FS / 2u + n - 2u, FS / 2u + n - 1u, UINT32_MAX};
        for (uint32_t t = 0; t < sizeof tails / sizeof *tails; ++t)
        for (uint32_t hits = 0; hits < 8; ++hits) {
            uint32_t tail = tails[t], expected = tail;
            br_fx_track_t st = {.tail_samples = tail, .previous_mod_mix = cfg.mod_mix};
            br_fx_track_t ref = st;
            for (uint32_t i = 0; i < n; ++i) {
                in[i] = i & 1u ? -2 : 2;
                if ((hits & 1u) && !i) in[i] = 3;
                if ((hits & 2u) && i == n / 2u) in[i] = -3;
                if ((hits & 4u) && i + 1u == n) in[i] = 3;
                mod[i] = (int32_t)i * 71 - 9435;
                br_fx_stage_emit_frame(1, i, 0, 0, 64, &ref, &s, &cfg, &c,
                                       in[i], mod[i], mod[i], 0, 0, 0, 0, &expected);
            }
            br_fx_stage_send_block(&st, 0, 0, 0, 64, 0, in, mod, n, &s, &cfg, &c,
                                   &tail, br_fx_track_stereo[0]);
            assert(tail == expected && !memcmp(&st, &ref, sizeof st));
            assert(!memcmp(br_fx_track_stereo[0], br_fx_track_stereo[1], n * sizeof br_fx_track_stereo[0][0]));
            for (uint32_t i = 0; i < n; ++i)
                assert(br_gr_send[br_gr_cur][0][i] == mod[i] * 81 / 127);
        }
    }
}

/* Check tap rounding on both sides of half a sample, at the write
 * cursor and at the valid-history boundary, including the full line. */
static void check_grid_reads(void)
{
    const uint32_t lengths[] = {0u, 1u, 37u, BR_FX_DELAY_SAMPLES - 1u,
                                BR_FX_DELAY_SAMPLES, BR_FX_DELAY_SAMPLES + 1u};
    int16_t line[BR_FX_DELAY_SAMPLES];
    for (uint32_t i = 0u; i < BR_FX_DELAY_SAMPLES; ++i)
        line[i] = (int16_t)(i * 97u + 123u);
    for (uint32_t i = 0u; i < sizeof lengths / sizeof *lengths; ++i)
    for (uint32_t j = 0u; j < sizeof lengths / sizeof *lengths; ++j)
    for (uint32_t frac = 0u; frac < 256u; ++frac) {
        uint32_t time = lengths[i] * 256u + frac;
        uint32_t pos = (BR_FX_DELAY_SAMPLES - frac) & (BR_FX_DELAY_SAMPLES - 1u);
        assert(br_fx_delay_grid_read(line, pos, time, lengths[j]) ==
               br_fx_delay_rate2_read(line, pos, BR_FX_DELAY_GRID_Q8(time), lengths[j]));
    }
}

/* Compare the grouped mono return with the original per-sample kernel,
 * including the full ring, resampler state and both existing return rows. */
static void check_mono_return(void)
{
    int16_t before[BR_FX_DELAY_SAMPLES], expected[BR_FX_DELAY_SAMPLES];
    int32_t input[BR_BLOCK], stereo[BR_BLOCK][2], left[BR_BLOCK], right[BR_BLOCK];
    int32_t scratch[BR_BLOCK];
    uint32_t seed = 1u;
    for (uint32_t engine = 0; engine < BR_DELAY_COUNT; ++engine)
    for (uint32_t shift = 0; shift <= 1; ++shift) {
        br_fx_init();
        br_gd_controls = (br_fx_controls_t){
            .delay_engine = engine, .delay_amount = 127, .delay_time = 65,
            .delay_storage_shift = shift, .delay_feedback = 27000,
            .delay_tap = {32, 64, 96, 128}, .delay_tape_alpha = 8000,
            .delay_hp_alpha = 300, .glitch_hold = 9, .glitch_step = 16
        };
        br_gd_state.delay_last_time = 65;
        br_gd_state.delay_storage_shift = shift;
        br_gd_state.delay_long_interp_phase = shift;
        for (uint32_t b = 0; b < 160u + BR_BLOCK / 2u; ++b) {
            uint32_t n = b % 3u == 0 ? 4u : b % 3u == 1 ? 124u : BR_BLOCK;
            br_gd_wide_fir = b % 4u < 2u;
            if (b >= 160u) {
                /* Every admitted partial length, including shorter than
                 * either FIR, with arbitrary wraps and both accumulators. */
                uint32_t k = b - 160u;
                n = 4u * (1u + k % (BR_BLOCK / 4u));
                br_gd_wide_fir = k >= BR_BLOCK / 4u;
                br_gd_controls.delay_amount = 1u + (k * 61u) % 127u;
                br_gd_state.delay_rate2_history_pos = (k * 3u) & 15u;
                br_gd_state.delay_long_pos[0] = (k * 5u) & 15u;
                br_gd_state.delay_echo_pos = (k * 7u) & 7u;
            }
            for (uint32_t i = 0; i < n; ++i) {
                seed = seed * 1664525u + 1013904223u;
                input[i] = (int32_t)(seed >> 16) - 32768;
                if (br_gd_wide_fir && b % 4u == 0u) input[i] *= 100;
                left[i] = 200; right[i] = -300;
            }
            br_fx_track_t ref = br_gd_state;
            memcpy(before, br_delay_line[0], sizeof before);
            br_fx_stage_delay_block(&ref, BR_PARTS, 0u, 0u, 0u, 0u, 0u,
                                    input, n, &br_gd_controls, stereo);
            memcpy(expected, br_delay_line[0], sizeof expected);
            memcpy(br_delay_line[0], before, sizeof before);
            scratch[8u + n / 2u] = 12345678;
            br_gd_run_mono(input, left, right, n, 0u, scratch);
            assert(scratch[8u + n / 2u] == 12345678);
            for (uint32_t i = 0; i < n; ++i) {
                int32_t echo = (stereo[i][0] - input[i]) / 4;
                assert(left[i] == 200 + echo && right[i] == -300 + echo);
            }
            assert(!memcmp(expected, br_delay_line[0], sizeof expected));
            assert(!memcmp(&ref, &br_gd_state, sizeof ref));
        }
    }
}

int main(void)
{
    check_grid_reads();
    check_mono_return();
    int32_t out[BR_BLOCK * 2u] = {0};
    uint32_t peak = 0u, advanced, prev;
    br_app_init(); br_fx_init();
    /* Seed two distinct track sends in the previous buffer, both routed into
     * one delay. The first row is also the summation destination. */
    br_gr_cur = 0u; prev = 1u; ++br_fx_block_seq;
    br_gd_run = 1u; br_gd_out_seq = br_fx_block_seq - 1u;
    br_gd_have[0] = br_gd_have[1] = 1u;
    br_gd_block_cursor = 0u;
    br_gd_send[0][BR_BLOCK] = 5000; br_gd_send[1][BR_BLOCK] = 7000;
    memset(&br_gd_controls, 0, sizeof br_gd_controls);
    br_gd_controls.delay_amount = 127u; br_gd_controls.delay_time = 64u;
    br_gd_controls.delay_tail_hold = BR_FX_TAIL_SAMPLES;
    br_gd_job(BR_BLOCK);
    assert(br_gr_send[prev][BR_GR_IN_ROW][0] == 12000);
    assert(br_gd_out_seq == br_fx_block_seq);
    advanced = br_gd_state.delay_pos;
    br_gd_job(BR_BLOCK); /* even an accidental duplicate invocation is inert */
    assert(br_gd_state.delay_pos == advanced);
    for (uint32_t i = 0u; i < BR_BLOCK; ++i) {
        int32_t x = br_gr_send[prev][BR_GR_WET_L_ROW][i];
        if (x < 0) x = -x;
        if ((uint32_t)x > peak) peak = (uint32_t)x;
    }
    assert(peak > 0u);
    /* The return is added to the bus after compressor, independent of whether
     * shared reverb runs. Reverb is suppressed for this check. */
    br_gr_run = 0u;
    br_gr_add_range(out, 0u, BR_BLOCK);
    for (uint32_t i = 0u; i < BR_BLOCK; ++i) {
        assert(out[2u * i] == br_gr_send[prev][BR_GR_WET_L_ROW][i]);
        assert(out[2u * i + 1u] == br_gr_send[prev][BR_GR_WET_R_ROW][i]);
    }
    assert(br_gd_state.delay_ring != 0u);
    /* With zero track output, a changing selected kick detector must not
     * compress the shared return: compare the complete finish path both ways. */
    {
        static int32_t bus[BR_PARTS][BR_BLOCK], bypassed[BR_BLOCK * 2u], compressed[BR_BLOCK * 2u];
        br_compressor_config_t c = BR_COMP_DEFAULTS;
        c.source = BR_COMP_DRUM_1; c.threshold = 0u; c.ratio = 7u; c.makeup = 0u; c.mix = 127u;
        br_comp_snapshot(&c, 2u); br_comp_reset_detector();
        br_fx_comp_key_part = BR_DRUM_PART; br_fx_job_kit[BR_DRUM_PART] = 1u;
        for (uint32_t p = 0u; p < BR_PARTS; ++p) {
            br_fx_track_silent_seq[p] = br_fx_block_seq - 1u;
            for (uint32_t i = 0u; i < BR_BLOCK; ++i)
                br_fx_track_stereo[p][i][0] = br_fx_track_stereo[p][i][1] = 0;
        }
        for (uint32_t i = 0u; i < BR_BLOCK; ++i) br_comp_key_row(BR_DRUM_PART)[i] = 120000;
        br_fx_meter_enable(0u); br_master_fx_init();
        br_fx_finish_block(bus, bypassed, BR_BLOCK, 0u, 0u);
        br_master_fx_init(); br_comp_reset_detector();
        br_fx_finish_block(bus, compressed, BR_BLOCK, 1u, 0u);
        assert(br_comp_reduction_q15 > 0u);
        assert(!memcmp(bypassed, compressed, sizeof bypassed));
    }
    /* Send stops: a live line continues ticking rather than being cleared. */
    br_gd_have[0] = br_gd_have[1] = 0u;
    br_fx_job_n = BR_BLOCK; br_gr_plan(); ++br_fx_block_seq;
    assert(br_gd_run);
    advanced = br_gd_state.delay_pos; br_gd_job(BR_BLOCK);
    assert(br_gd_state.delay_pos != advanced || br_gd_state.delay_ring);
#if BR_CHORD_VOICE
    assert(!br_fx_delay_free(0u)); /* active global tail */
    assert(!br_fx_delay_lend(0u, 0u));
    for (uint32_t p = 1u; p < BR_PARTS; ++p) {
        assert(br_fx_delay_free(p));
        assert(br_fx_delay_lend(p, 0u) == (uint8_t *)br_delay_line[p]);
        br_fx_delay_unlend(p);
    }
    /* Under the established notes-before-delay policy, voice 0 can borrow
     * the active global line; global processing is suspended until return. */
    assert(br_fx_delay_lend(0u, 1u) == (uint8_t *)br_delay_line[0]);
    /* A control change during the loan must never resample the borrowed line. */
    br_delay_line[0][0] = 12345;
    br_effective_fx[0].delay_time = 127u;
    br_fx_prepare_track_controls(0u, &br_effective_sound[0], &br_effective_fx[0], &br_fx_controls[0], 60u);
    assert(br_delay_line[0][0] == 12345);
    br_fx_job_n = BR_BLOCK; br_gr_plan(); ++br_fx_block_seq;
    assert(!br_gd_run);
    br_fx_delay_unlend(0u);
    assert(!br_gd_state.delay_ring && !br_gd_pending);
    for (uint32_t i = 0u; i < BR_FX_DELAY_SAMPLES; ++i) assert(br_delay_line[0][i] == 0);
#endif
    br_fx_init();
    assert(!br_gd_state.delay_ring && !br_gd_run);
    for (uint32_t i = 0u; i < BR_FX_DELAY_SAMPLES; ++i) assert(br_delay_line[0][i] == 0);
    /* Vary block lengths across the BR_BLOCK latency and ring wrap. The
     * captured shared-delay input must be the send exactly BR_BLOCK frames
     * earlier, even when a larger block follows a smaller one. */
    {
        static const uint32_t sizes[] = {64u, 1u, 256u, 7u, 128u, 3u, 255u, 32u};
        uint32_t elapsed = 0u;
        br_fx_init();
        memset(&br_gd_controls, 0, sizeof br_gd_controls);
        br_gd_controls.delay_amount = 127u; br_gd_controls.delay_time = 64u;
        for (uint32_t b = 0u; b < 32u; ++b) {
            uint32_t n = sizes[b % (sizeof sizes / sizeof sizes[0])];
            br_fx_job_n = n; ++br_fx_block_seq; br_gr_plan();
            for (uint32_t i = 0u; i < n; ++i) {
                uint32_t at = (br_gd_block_cursor + i) % (2u * BR_BLOCK);
                br_gd_send[0][at] = (int32_t)((elapsed + i) % 1000u) + 1;
                br_gd_send[1][at] = 2;
            }
            br_gd_have[0] = br_gd_have[1] = 1u;
            if (br_gd_run) {
                br_gd_job(n);
                uint32_t old = br_gr_cur ^ 1u;
                for (uint32_t i = 0u; i < n; ++i) {
                    uint32_t t = elapsed + i;
                    int32_t expected = t < BR_BLOCK ? 0 : (int32_t)((t - BR_BLOCK) % 1000u) + 3;
                    assert(br_gr_send[old][BR_GR_IN_ROW][i] == expected);
                }
            } else assert(elapsed + n <= BR_BLOCK);
            elapsed += n;
        }
    }
    /* Exhaust range boundaries and compare the exact narrow arithmetic with
     * the independently widened helper at every FIR ring position. */
    {
        int32_t h[16]; uint32_t seed = 0x12345678u;
        int32_t mixed[BR_BLOCK];
        memset(br_gd_send, 0, sizeof br_gd_send);
        memset(br_gd_state.delay_rate2_send_history, 0, sizeof br_gd_state.delay_rate2_send_history);
        /* Put the only extreme at each frame, including either side of a
         * wrapped segment. A sample just beyond the block must not count. */
        br_gd_block_cursor = BR_BLOCK - 7u;
        for (int32_t sign = -1; sign <= 1; sign += 2) {
            for (uint32_t k = 0; k < BR_BLOCK; ++k) {
                uint32_t at = (2u * BR_BLOCK - 7u + k) % (2u * BR_BLOCK);
                br_gd_send[0][at] = sign * 524283;
                br_gd_send[1][at] = sign;
                assert(!br_gd_collect(mixed, BR_BLOCK));
                assert(mixed[k] == sign * 524284);
                br_gd_send[1][at] = sign * 2;
                assert(!br_gd_collect(mixed, k));
                assert(br_gd_collect(mixed, k + 1u));
                assert(mixed[k] == sign * 524285);
                br_gd_send[0][at] = br_gd_send[1][at] = 0;
            }
            for (uint32_t k = 0; k < 16; ++k) {
                br_gd_state.delay_rate2_send_history[k] = sign * 131071;
                assert(!br_gd_collect(mixed, BR_BLOCK));
                br_gd_state.delay_rate2_send_history[k] += sign;
                assert(br_gd_collect(mixed, BR_BLOCK));
                br_gd_state.delay_rate2_send_history[k] = 0;
            }
        }
        for (uint32_t trial = 0u; trial < 2000u; ++trial) {
            for (uint32_t k = 0u; k < 16u; ++k) {
                seed = seed * 1664525u + 1013904223u;
                h[k] = (int32_t)(seed % 262143u) - 131071;
            }
            for (uint32_t pos = 0u; pos < 16u; ++pos) {
                int32_t fast = br_fx_clip_ram((BR_FX_DELAY_HB(h, pos, 15u) + 4096) >> 13, -65535, 65535);
                assert(fast == br_gd_wide_send(h, pos));
            }
        }
    }
    /* Four full-range track sends may sum to 64M: the global input FIR must
     * widen before its final clamp. Also suitable for UBSan builds. */
    {
        uint32_t positive = 0u;
        br_fx_init(); ++br_fx_block_seq;
        br_gr_cur = 0u; br_gd_block_cursor = 0u; br_gd_run = 1u;
        memset(&br_gd_controls, 0, sizeof br_gd_controls);
        br_gd_controls.delay_amount = 127u; br_gd_controls.delay_time = 64u;
        for (uint32_t i = 0u; i < BR_BLOCK; ++i)
            br_gd_send[0][BR_BLOCK + i] = br_gd_send[1][BR_BLOCK + i] = 32000000;
        br_gd_job(BR_BLOCK);
        assert(br_gd_wide_fir);
        for (uint32_t i = 0u; i < BR_BLOCK; ++i)
            assert(br_gr_send[1][BR_GR_IN_ROW][i] == 64000000);
        for (uint32_t i = 0u; i < BR_FX_DELAY_SAMPLES; ++i) positive |= br_delay_line[0][i] > 0;
        assert(positive);
        /* Small input immediately after an extreme block must keep the wide
         * path while old history remains; the next fully narrow block may
         * safely return to the 32-bit path. */
        br_gd_block_cursor = BR_BLOCK; ++br_fx_block_seq;
        for (uint32_t i = 0u; i < BR_BLOCK; ++i) br_gd_send[0][i] = br_gd_send[1][i] = 1000;
        br_gd_job(BR_BLOCK); assert(br_gd_wide_fir);
        br_gd_block_cursor = 0u; ++br_fx_block_seq;
        for (uint32_t i = 0u; i < BR_BLOCK; ++i)
            br_gd_send[0][BR_BLOCK + i] = br_gd_send[1][BR_BLOCK + i] = 1000;
        br_gd_job(BR_BLOCK); assert(!br_gd_wide_fir);
    }
    {
        static int32_t regular[2048], varying[2048];
        impulse_run(regular, 0u, 0u, 2048u); impulse_run(varying, 1u, 0u, 2048u);
        if (memcmp(regular, varying, sizeof regular)) {
            uint32_t printed = 0u;
            for (uint32_t i = 0u; i < 2048u && printed < 16u; ++i)
                if (regular[i] != varying[i]) {
                    fprintf(stderr, "first-diff[%u]: regular=%ld varying=%ld\n", i,
                            (long)regular[i], (long)varying[i]);
                    ++printed;
                }
        }
        assert(!memcmp(regular, varying, sizeof regular));
        uint32_t heard = 0u;
        for (uint32_t i = 0u; i < 2048u; ++i) heard |= regular[i] != 0;
        assert(heard);
        /* The same control transitions, including an odd-frame enable and
         * send-off during the tail, must be partition-independent. */
        impulse_run(regular, 0u, 63u, 700u); impulse_run(varying, 1u, 63u, 700u);
        assert(!memcmp(regular, varying, sizeof regular));
    }
    {
        /* An enabled send with no input need not make the device report that
         * sound is ringing merely because its delay clock runs. */
        br_fx_init();
        for (uint32_t p = 0u; p < BR_PARTS; ++p) br_effective_sound[p].delay = 0u;
        br_effective_sound[0].delay = 127u;
        memset(&br_gd_controls, 0, sizeof br_gd_controls);
        br_gd_controls.delay_amount = 127u;
        br_fx_job_n = BR_BLOCK; ++br_fx_block_seq; br_gr_plan();
        assert(br_gd_run); br_gd_job(BR_BLOCK);
        assert(br_fx_quiet());
    }
    check_send_gain();
    check_track_sends();
    check_mod_tail();
#if BR_FX_JOIN_SENDS
    check_joined_sends();
#endif
    puts("PASS global delay sum, single job, tail, return, reset and variable blocks");
    return 0;
}
