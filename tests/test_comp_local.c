/* The block-local compressor step must match br_comp_next_mix_gain exactly:
 * same gain every frame and the same state after storing, for every source,
 * across randomized settings and detector sequences. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>

static uint32_t rng = 0x1234567u;
static uint32_t next_rand(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

typedef struct {
    int32_t envelope; uint32_t hold, gain, reduction, from, to, phase, valid, reseed;
} snap_t;
static snap_t snap(void)
{
    snap_t s = {br_comp_envelope, br_comp_hold_left, br_comp_gain_q15, br_comp_reduction_q15,
                br_comp_gain_target_from_q15, br_comp_gain_target_to_q15,
                br_comp_gain_target_phase, br_comp_gain_target_valid, br_comp_gain_target_reseed};
    return s;
}
static void put(const snap_t *s)
{
    br_comp_envelope = s->envelope; br_comp_hold_left = s->hold; br_comp_gain_q15 = s->gain;
    br_comp_reduction_q15 = s->reduction; br_comp_gain_target_from_q15 = s->from;
    br_comp_gain_target_to_q15 = s->to; br_comp_gain_target_phase = s->phase;
    br_comp_gain_target_valid = s->valid; br_comp_gain_target_reseed = s->reseed;
}

/* The two compressor implementations share these helpers. Use division
 * as an independent check on both sides of each fast-path boundary. */
static void check_rounding(void)
{
    static const int32_t samples[] = {
        INT32_MIN, -131069, -65537, -65536, -65535, -9, -8, -7, -1,
        0, 1, 7, 8, 9, 65534, 65535, 65536, 131069, INT32_MAX
    };
    static const uint32_t gains[] = {0, 1, 16383, 32767, 32768, 32769, 519337};
    for (unsigned i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
        int32_t x = samples[i];
        assert(br_comp_div4_toward_zero(x) == x / 4);
        assert(br_comp_div8_toward_zero(x) == x / 8);
        for (unsigned j = 0; j < sizeof gains / sizeof gains[0]; ++j) {
            uint32_t q = gains[j];
            int64_t product = (int64_t)x * q;
            int64_t expected = product / 32768;
            if (x >= -65536 && x <= 65535 && q <= 32768 && product % 32768 < 0)
                --expected;
            assert(br_comp_mul_q15(x, q) == (int32_t)expected);
        }
    }
}

/* Compare signed interpolation with the original reciprocal on both sides
 * of unity, for every compressed Q15 gain, makeup setting and mix. */
static void check_mix_gain(void)
{
    for (uint32_t db = 0; db <= 24u; ++db) {
        uint32_t makeup = br_comp_makeup_q15(db);
        for (uint32_t gain = 0; gain <= 32768u; ++gain) {
            int32_t wet = (int32_t)(((uint64_t)gain * makeup) >> 15);
            for (uint32_t mix = 0; mix <= 128u; ++mix) {
                int32_t delta = (wet - 32768) * (int32_t)(mix > 127u ? 127u : mix);
                uint32_t expected = (uint32_t)(32768 + br_fx_div127(delta));
                assert(br_comp_mix_gain(gain, makeup, mix) == expected);
            }
        }
    }
}

/* A block without a compressor sample cannot consume the pending reset
 * or update the gain meter. The first real frame must do both. */
static void check_skipped_reset(void)
{
    static int32_t bus[BR_PARTS][BR_BLOCK], out[BR_BLOCK * 2u];
    br_app_init();
    br_fx_meter_enable(0u);
    br_compressor_config_t c = BR_COMP_DEFAULTS;
    c.source = BR_COMP_ALL;
    c.mix = 127u;
    br_comp_snapshot(&c, 20000u);
    br_comp_reset_detector();
    br_fx_comp_key_part = BR_PARTS;
    br_gr_run = 0u;
    bus[0][0] = 12000;
    const snap_t pending = snap();
    assert(pending.reseed);
    br_fx_finish_block(bus, out, 0u, 1u, 0u);
    const snap_t empty = snap();
    assert(!memcmp(&pending, &empty, sizeof pending));
    br_fx_finish_block(bus, out, 1u, 1u, 1u);
    const snap_t dry = snap();
    assert(!memcmp(&pending, &dry, sizeof pending));

    ++br_fx_block_seq;
    for (unsigned p = 0; p < BR_PARTS; ++p) {
        br_fx_track_silent_seq[p] = br_fx_block_seq - 1u;
        br_fx_track_stereo[p][0][0] = p ? 0 : 12000;
        br_fx_track_stereo[p][0][1] = 0;
    }
    (void)br_comp_next_mix_gain(12000, BR_COMP_ALL);
    const snap_t expected = snap();
    put(&pending);
    br_fx_finish_block(bus, out, 1u, 1u, 0u);
    const snap_t actual = snap();
    assert(!actual.reseed);
    assert(!memcmp(&actual, &expected, sizeof actual));
}

int main(void)
{
    /* Every possible signed difference between two compressor gains. */
    for (int32_t d = -32768; d <= 32768; ++d) {
        int32_t start = d < 0 ? 32768 : 0;
        int32_t step = d / 96;
        if (!step && d) step = d > 0 ? 1 : -1;
        assert(br_comp_gain_slew96(start, start + d) == start + step);
    }
    check_rounding();
    check_mix_gain();
    uint64_t steps = 0;
    for (uint32_t config = 0u; config < 400u; ++config) {
        br_compressor_config_t c = BR_COMP_DEFAULTS;
        c.source = 1u + next_rand() % 8u;
        c.threshold = next_rand() % 128u; c.ratio = next_rand() % 128u;
        c.attack = next_rand() % 128u; c.release = next_rand() % 128u;
        c.hold = next_rand() % 128u; c.makeup = next_rand() % 128u; c.mix = next_rand() % 128u;
        br_comp_snapshot(&c, config + 1u);
        br_comp_reset_detector();
        for (uint32_t block = 0u; block < 6u; ++block) {
            int32_t detectors[BR_BLOCK];
            uint32_t shape = next_rand() % 4u;
            for (uint32_t i = 0u; i < BR_BLOCK; ++i) {
                int32_t d = shape == 0 ? 0 : shape == 1 ? (int32_t)(next_rand() % 140000u) :
                            shape == 2 ? (int32_t)(next_rand() % 40000u) : (i < 64u ? 120000 : 0);
                detectors[i] = d;
            }
            const uint32_t source = br_comp_cached.source;
            const snap_t start = snap();
            uint32_t global_gain[BR_BLOCK];
            for (uint32_t i = 0u; i < BR_BLOCK; ++i)
                global_gain[i] = br_comp_next_mix_gain(detectors[i], source);
            const snap_t after_global = snap();
            put(&start);
            br_comp_local_t local;
            br_comp_local_load(&local);
            for (uint32_t i = 0u; i < BR_BLOCK; ++i, ++steps)
                assert(br_comp_local_next(&local, detectors[i], source) == global_gain[i]);
            br_comp_local_store(&local);
            const snap_t after_local = snap();
            assert(!memcmp(&after_global, &after_local, sizeof after_local));
        }
    }
    /* The rest condition used by the silent finish path is a fixed point. */
    for (uint32_t config = 0u; config < 2000u; ++config) {
        br_compressor_config_t c = BR_COMP_DEFAULTS;
        c.source = 1u + next_rand() % 8u;
        c.threshold = next_rand() % 128u; c.ratio = next_rand() % 128u;
        c.attack = next_rand() % 128u; c.release = next_rand() % 128u;
        c.hold = next_rand() % 128u; c.makeup = next_rand() % 128u; c.mix = next_rand() % 128u;
        br_comp_snapshot(&c, 5000u + config);
        br_comp_envelope = 0; br_comp_hold_left = 0u; br_comp_gain_q15 = 32768u;
        br_comp_reduction_q15 = 0u; br_comp_gain_target_reseed = 0u; br_comp_gain_target_valid = 1u;
        br_comp_gain_target_from_q15 = br_comp_gain_target_to_q15 = 32768u;
        br_comp_gain_target_phase = next_rand() % BR_FX_COMP_IDLE_STEPS;
        assert(br_fx_comp_at_rest(BR_BLOCK));
        const snap_t rest = snap();
        for (uint32_t k = 0u; k < BR_FX_COMP_IDLE_STEPS; ++k)
            (void)br_comp_next_mix_gain(0, br_comp_cached.source);
        const snap_t after = snap();
        assert(!memcmp(&rest, &after, sizeof after));
    }
    check_skipped_reset();
    printf("compressor block-local step matches the global step over %llu frames\n",
           (unsigned long long)steps);
    return 0;
}
