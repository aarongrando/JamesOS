/* Differential exercise of the actual streamed master worker with a fully
 * published producer and bounded simulated frontiers. */
#define DINGHY_HOST 1
#define BR_FX_STREAM_COALESCE_TEST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

#if defined(BR_TEST_LAST_CHANNEL)
#include <pthread.h>
#include <sched.h>
#include <time.h>
#if !BR_LAST_CHANNEL
#error "Right channel handoff missing from fixture"
#endif
static uint32_t force_timeout, finished, handed, last_width;
static uint32_t br_right_test_ticks(void)
{
    static uint32_t ticks;
    if (force_timeout) return ticks += BR_AUDIO_C1_HANG_TICKS;
    assert(clock() < 30 * CLOCKS_PER_SEC);
    sched_yield();
    return ticks;
}
static void *consume(void *unused)
{
    (void)unused;
    assert(br_fx_worker_track_batch(&br_fx_finish_stream_job));
    __atomic_store_n(&finished, 1u, __ATOMIC_RELEASE);
    return NULL;
}
static void run_stereo(uint32_t n)
{
    pthread_t worker;
    last_width = finished = 0u;
    assert(!BR_RIGHT_LOAD());
    assert(!pthread_create(&worker, NULL, consume, NULL));
    while (!__atomic_load_n(&finished, __ATOMIC_ACQUIRE)) {
        uint32_t frames = BR_RIGHT_LOAD();
        if (frames) {
            assert(frames >= 48u && frames <= n);
            last_width = frames;
            br_finish_right(frames);
            ++handed;
            break;
        }
        sched_yield();
    }
    assert(!pthread_join(worker, NULL));
    assert(!BR_RIGHT_LOAD() && !br_last_range && !br_master_state.ladder_pre);
}
#endif

static uint32_t rng = 0x924d7521u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static uint64_t hash_bytes(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}
#if !BR_MASTER_SPLIT_CORES && BR_FX_MASTER_LADDER_HEADROOM_SHIFT == 1
/* Compare the in-place channel with individual low-pass samples at
 * every tick offset. Include moving controls, out-of-range inputs,
 * guards on both sides and the other channel's words. */
static void check_channel_stride(void)
{
    const int32_t edge[] = {INT32_MIN, -600000, -524289, -524288, -524287,
        -3, -2, -1, 0, 1, 2, 3, 524286, 524287, 524288, 600000, INT32_MAX};
    int32_t ref[2 * BR_BLOCK + 2], test[2 * BR_BLOCK + 2];
    for (unsigned ch = 0; ch < 2; ++ch) {
        for (uint32_t r = 0; r < 2; ++r) {
            for (uint32_t tick = 1; tick <= 16; ++tick) {
                br_filter_t *f = &br_master_state.ladder[ch];
                br_filter_init(f);
                f->mix = 32767;
                f->ladder_tick = tick;
                br_master_state.resonance = r ? 127 : 0;
                for (uint32_t j = 0; j < 63; ++j) {
                    uint32_t n = j % 3 ? 1 + (j * 47) % BR_BLOCK : BR_BLOCK;
                    br_master_state.controls_stable = j & 1;
                    br_master_state.filter = (j * 31) % 63;
                    br_master_cached.filter = (j & 1) ? br_master_state.filter : 62 - br_master_state.filter;
                    br_master_cached.resonance = (j & 1) ? br_master_state.resonance : 127 - br_master_state.resonance;
                    br_master_filter_fine = (j & 1) ? -128 : 127;
                    uint32_t fit = (j >> 1) & 1u;
                    for (uint32_t i = 0; i < 2 * BR_BLOCK + 2; ++i) {
                        int32_t x = edge[(i + j) % (sizeof edge / sizeof *edge)];
                        if (fit && x < -524288) x = -524288;
                        if (fit && x > 524287) x = 524287;
                        test[i] = ref[i] = x;
                    }
                    br_filter_t initial = *f;
                    uint32_t cf = br_master_state.filter, cr = br_master_state.resonance;
                    for (uint32_t i = 0; i < n; ++i) {
                        int32_t *in = &ref[1 + 2 * i + ch];
                        int32_t x = *in >> 1;
                        if (x > 262144) x = 262144;
                        if (x < -262144) x = -262144;
                        cf += (cf < br_master_cached.filter) - (cf > br_master_cached.filter);
                        cr += (cr < br_master_cached.resonance) - (cr > br_master_cached.resonance);
                        int32_t fine = cf == br_master_cached.filter ? br_master_filter_fine : 0;
                        int32_t y = br_filter_ladder_fine(f, x, cf, cr, fine);
                        *in = (int32_t)((uint32_t)*in + ((uint32_t)(y - x) << 1));
                    }
                    br_filter_t expected = *f;
                    *f = initial;
                    br_master_ladder_channel(test + 1, n, ch, fit, 0);
                    assert(!memcmp(ref, test, sizeof test));
                    assert(!memcmp(f, &expected, sizeof expected));
                }
            }
        }
    }
}
#endif

int main(void) {
    static const uint32_t sizes[] = {1u, 16u, 31u, 64u, 127u, 256u};
    int32_t audio[BR_BLOCK * 2u];
#if !BR_MASTER_SPLIT_CORES && BR_FX_MASTER_LADDER_HEADROOM_SHIFT == 1
    check_channel_stride();
    br_master_filter_fine = 0;
#endif
    br_app_init(); fm1_ms = 1000u;
    for (uint32_t b = 0u; b < 420u; ++b) {
        uint32_t n = sizes[b % (sizeof sizes / sizeof sizes[0])];
        uint32_t mode = (b / 6u) % 7u;
        /* Cycle the handoff threshold, odd widths and an oversized
         * unclipped input alongside the ordinary short slices. */
        if (mode == 5u && b % 6u == 5u) {
            static const uint32_t ends[] = {47u, 48u, 49u, 95u, 117u, 128u, 255u, 256u};
            n = b / 42u >= 8u ? BR_BLOCK : ends[(b / 42u) % 8u];
        }
        ++br_master.revision;
        br_master.fx.filter = mode >= 5u ? 54u : mode == 2u ? 40u : mode == 3u ? 90u : 64u;
        br_master.fx.resonance = mode >= 5u ? 48u : mode == 3u ? 70u : 0u;
        br_master.fx.heat_type = mode >= 5u ? BR_HEAT_SAT : mode == 4u ? BR_HEAT_BIT : BR_HEAT_WOW;
        br_master.fx.heat_amount = mode == 4u ? 22u : 22u + (b % 60u);
        br_master.fx.env_depth = 0;
        ++br_master.revision;
        memset(&br_gf, 0, sizeof br_gf);
        br_master_fx_init();
        /* mode 1 is an insufficient WOW tail, so it must retain 16 slices. */
        br_master_state.wow_tail = mode == 1u ? 1u : BR_BLOCK;
        br_master_state.wow_valid_samples = 256u;
        if (mode >= 5u) {
            br_master_state.wow_tail = 0u;
            br_master_state.filter_tail = FS / 4u + n - (mode == 6u);
            for (unsigned ch = 0; ch < 2; ++ch) {
                br_master_state.ladder[ch].mix = 32767;
                br_master_state.ladder[ch].ladder_tick = 1u + (b & 15u);
            }
        }
        for (uint32_t ch = 0u; ch < 2u; ++ch)
            for (uint32_t i = 0u; i < 256u; ++i)
                br_master_wow_line[ch][i] = (int32_t)(rnd() % 60001u) - 30000;
        for (uint32_t i = 0u; i < n * 2u; ++i)
            audio[i] = (mode == 1u || mode == 6u || b % 9u == 0u) ? 0 : (int32_t)(rnd() % 60001u) - 30000;
        if (mode == 5u && b / 42u == 6u) audio[0] = 600000;
        br_gr_run = 0u;
        memset(&br_fx_finish_stream_job, 0, sizeof br_fx_finish_stream_job);
        br_fx_finish_stream_job.out = audio; br_fx_finish_stream_job.n = n;
        BR_FX_STREAM_PUBLISH_PRODUCED(&br_fx_finish_stream_job, n);
#if BR_FX_STREAM_COALESCE_READY
        /* Test full availability and progressively capped frontiers. */
        br_fx_coalesce_test_cap = b % 3u == 0u ? 16u : b % 3u == 1u ? 32u : 0u;
        if (mode == 5u && n == BR_BLOCK && b / 42u == 8u)
            br_fx_coalesce_test_cap = 208u;
        if (mode == 5u && n == BR_BLOCK && b / 42u == 9u)
            br_fx_coalesce_test_cap = 144u;
        uint32_t before = br_fx_coalesce_test_hits;
#endif
#if defined(BR_TEST_LAST_CHANNEL)
        run_stereo(n);
        /* When the producer publishes the rest, spare the entire
         * second half for the two channels to finish together. */
        if (br_fx_coalesce_test_cap == 208u || br_fx_coalesce_test_cap == 144u)
            assert(last_width == BR_BLOCK / 2u);
#else
        assert(br_fx_worker_track_batch(&br_fx_finish_stream_job));
#endif
#if BR_FX_STREAM_COALESCE_READY
        if ((mode != 0u && mode != 5u) || n <= 16u || br_fx_coalesce_test_cap == 16u)
            assert(br_fx_coalesce_test_hits == before);
        else if (mode == 5u)
            assert(br_fx_coalesce_test_hits > before);
#endif
        uint64_t h = UINT64_C(1469598103934665603);
        h = hash_bytes(h, audio, n * 2u * sizeof *audio);
        h = hash_bytes(h, &br_master_state, sizeof br_master_state);
        h = hash_bytes(h, br_master_wow_line, sizeof br_master_wow_line);
        h = hash_bytes(h, &br_master_cached, sizeof br_master_cached);
        assert(fwrite(&h, sizeof h, 1u, stdout) == 1u);
    }
#if BR_FX_STREAM_COALESCE_READY
    assert(br_fx_coalesce_test_hits > 0u);
#endif
#if defined(BR_TEST_LAST_CHANNEL)
    assert(handed > 0u);
    /* CPU0 never acknowledges. CPU1 must report failure before limiting
     * or scaling either channel, even if its own channel is complete. */
    br_master_state.filter_tail = FS * 2u;
    for (uint32_t i = 0; i < BR_BLOCK; ++i) {
        audio[2u * i] = 1;
        audio[2u * i + 1u] = 120000;
    }
    br_fx_finish_stream_job.scale = 1u;
    br_fx_finish_stream_job.gain_q12 = 0;
    force_timeout = 1u;
    assert(!br_fx_worker_track_batch(&br_fx_finish_stream_job));
    assert(BR_RIGHT_LOAD() == BR_BLOCK && !br_master_state.ladder_pre && !br_last_range);
    for (uint32_t i = 0; i < BR_BLOCK; ++i) assert(audio[2u * i + 1u] == 120000);
#endif
    return 0;
}
