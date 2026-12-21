/* SPDX-License-Identifier: GPL-3.0-only
 * Differential stream for centered WOW, low-pass SAT and full master state. */
#define DINGHY_HOST 1
#define BR_FX_MASTER_CENTER_WOW_XIP_TEST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
#if BR_FX_MASTER_CENTER_WOW_XIP && !BR_MASTER_CENTER_WOW_XIP_ACTIVE
#error "center WOW differential candidate must activate the specialization"
#endif

static uint32_t rng = 0x429d7521u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static uint64_t hash_bytes(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}
static void capture(const int32_t *stereo, uint32_t n) {
    uint64_t h = 1469598103934665603ull;
    h = hash_bytes(h, stereo, n * 2u * sizeof *stereo);
    h = hash_bytes(h, &br_master_state, sizeof br_master_state);
    h = hash_bytes(h, br_master_wow_line, sizeof br_master_wow_line);
    h = hash_bytes(h, &br_master_cached, sizeof br_master_cached);
    assert(fwrite(&h, sizeof h, 1, stdout) == 1);
}
int main(void) {
    /* Compare wide blends with a full-width product, including deltas
     * either side of the old shortcut and the signed endpoints. */
    static const int32_t deltas[] = {
        INT32_MIN, INT32_MIN + 1, -16909005, -16909004, -16909003,
        -65536, -65535, -128, -127, -126, -1, 0, 1, 126, 127, 128,
        65535, 65536, 16909003, 16909004, 16909005, INT32_MAX - 1, INT32_MAX
    };
    for (uint32_t mix = 0; mix <= 127u; ++mix) {
        for (unsigned j = 0; j < sizeof deltas / sizeof deltas[0]; ++j) {
            int32_t d = deltas[j];
            assert(br_fx_blend127_wide(d, mix) == (int64_t)d * mix / 127);
        }
        for (int32_t r = -126; r <= 126; ++r) {
            int32_t d = (r < 0 ? -127000000 : 127000000) + r;
            assert(br_fx_blend127_wide(d, mix) == (int64_t)d * mix / 127);
        }
    }
    int32_t audio[512];
    static const uint32_t sizes[] = {1, 16, 32, 63, 127, 256};
#if BR_FX_MASTER_CENTER_WOW_XIP
    /* Exact replacement for the generic XIP interpolation's RAM divide. */
    static const int32_t edge[] = {INT32_MIN, INT32_MIN + 1, -65537, -256, -255, -1,
                                   0, 1, 255, 256, 65537, INT32_MAX};
    for (uint32_t j = 0; j < sizeof edge / sizeof edge[0]; ++j)
        assert(br_master_interp_div8(edge[j]) == br_fx_div_pow2(edge[j], 8u));
    for (uint32_t j = 0; j < 200000u; ++j) {
        int32_t x = (int32_t)rnd();
        assert(br_master_interp_div8(x) == br_fx_div_pow2(x, 8u));
    }
    /* Compare both polarities through the clip boundary at every gain. */
    for (uint32_t amount = 0; amount <= 127u; ++amount) {
        int32_t gain = 128 + 4 * (int32_t)amount;
        uint32_t mix_gain = br_master_q15_mix_gain(amount);
        for (int32_t dry = -65536; dry <= 65536; ++dry) {
            int32_t x = dry < -65535 ? -65535 : dry > 65535 ? 65535 : dry;
            x = x * gain / 128;
            x = x < -65535 ? -65535 : x > 65535 ? 65535 : x;
            x = br_fx_softclip_table_bounded(x);
            int32_t expected = dry + (mix_gain ?
                br_master_xip_mix(x - dry, amount, mix_gain) :
                br_fx_blend127_wide(x - dry, amount));
            assert(br_master_xip_shape(dry, amount, (uint32_t)gain, mix_gain) == expected);
        }
    }
    br_master_saturation_mix_gain_q15 = 0;
    rng = 0x429d7521u;
#endif
    br_app_init(); fm1_ms = 1000u;
    memset(&br_gf, 0, sizeof br_gf);
    br_master.fx.env_depth = 0;
    br_master.fx.filter = 64;
    br_master.fx.resonance = 0;
    br_master.fx.heat_type = BR_HEAT_BIT;
    br_master.fx.heat_amount = 22;
    br_master_fx_init();
    for (uint32_t block = 0; block < 3200; ++block) {
        const uint32_t section = (block / 100u) % 16u;
        const uint32_t n = sizes[block % (sizeof sizes / sizeof sizes[0])];
        uint32_t filter = 64u, heat = BR_HEAT_BIT, amount = 22u;
        switch (section) {
        case 0: filter = 64; heat = BR_HEAT_WOW; amount = 22; break;
        case 1: filter = 63; heat = BR_HEAT_BIT; amount = 127; break;
        case 2: filter = 35; heat = BR_HEAT_BIT; amount = 22; break;
        case 3: filter = 64; heat = BR_HEAT_BIT; amount = 22; break;
        case 4: filter = 87; heat = BR_HEAT_SAT; amount = 43; break;
        case 5: filter = 64; heat = BR_HEAT_BIT; amount = 22; break;
        case 6: filter = 64; heat = BR_HEAT_WOW; amount = 80; break;
        case 7: filter = 64; heat = BR_HEAT_BIT; amount = 22; break;
        case 8: filter = 63; heat = BR_HEAT_BIT; amount = 1; break;
        case 9: filter = 64; heat = BR_HEAT_BIT; amount = 0; break;
        case 10: filter = 64; heat = BR_HEAT_BIT; amount = 3; break;
        case 11: filter = 54; heat = BR_HEAT_SAT; amount = 31; break;
        case 12: filter = 44; heat = BR_HEAT_SAT; amount = 127; break;
        case 13: filter = 32; heat = BR_HEAT_SAT; amount = 0; break;
        case 14: filter = 24; heat = BR_HEAT_SAT; amount = 1; break;
        default: filter = 65; heat = BR_HEAT_BIT; amount = 64; break;
        }
        ++br_master.revision;
        br_master.fx.filter = filter;
        br_master.fx.resonance = (block / 127u) % 128u;
        br_master.fx.heat_type = heat;
        br_master.fx.heat_amount = amount;
        ++br_master.revision;
        for (uint32_t i = 0; i < 2u * n; ++i)
            audio[i] = (block % 13u < 3u) ? 0 : (int32_t)(rnd() & 0x3fffffu) - 0x1fffff;
        if (block % 97u == 0u) { audio[0] = INT32_MIN; if (n > 1u) audio[3] = INT32_MAX; }
        if (br_master_fx_begin_block(n)) {
            uint32_t first = 0;
            /* Empty ranges and odd/small slices exercise range boundaries. */
            br_master_fx_process_range(audio, 0, 0);
            capture(audio, n);
            while (first < n) {
                uint32_t end = first + 1u + rnd() % 31u;
                if (end > n) end = n;
                br_master_fx_process_range(audio, first, end);
                capture(audio, n);
                first = end;
            }
        } else capture(audio, n);
    }
    /* Explicit fade, validity, wrap and first-read boundaries, including a
     * silent slice and a range whose tail reaches zero while WOW stays on. */
    static const uint32_t tails[] = {0u, 1u, 63u, 64u, 65u, 255u, 256u};
    for (uint32_t t = 0; t < sizeof tails / sizeof tails[0]; ++t) {
        for (uint32_t v = 0; v < 7u; ++v) {
            ++br_master.revision;
            br_master.fx.filter = 64u; br_master.fx.resonance = 0u;
            br_master.fx.heat_type = BR_HEAT_WOW; br_master.fx.heat_amount = 22u;
            ++br_master.revision;
            br_master_fx_init();
            assert(br_master_fx_begin_block(32u));
            br_master_state.wow_phase = 0xfffff000u;
            br_master_state.wow_pos = v & 1u ? 255u : 0u;
            br_master_state.wow_tail = tails[t];
            uint32_t delay = (uint32_t)(16384 + br_fx_wow_div1016(
                br_fx_tri(br_master_state.wow_phase + br_master_state.stable_wow_phase_inc) * 22)) >> 8;
            uint32_t counts[] = {0u, 1u, delay - 1u, delay, delay + 1u, 255u, 256u};
            br_master_state.wow_valid_samples = counts[v];
            for (uint32_t ch = 0; ch < 2u; ++ch)
                for (uint32_t j = 0; j < 256u; ++j)
                    br_master_wow_line[ch][j] = (int32_t)(j * 499u + ch * 73u) - 60000;
            for (uint32_t j = 0; j < 64u; ++j)
                audio[j] = t & 1u ? 0 : (int32_t)(j * 499u) - 15000;
            br_master_fx_process_range(audio, 0u, 32u);
            capture(audio, 32u);
        }
    }
#if BR_FX_MASTER_CENTER_WOW_XIP
    assert(br_master_center_wow_xip_hits > 100u);
    assert(br_master_ladder_heat_hits > 100u);
#endif
    return 0;
}
