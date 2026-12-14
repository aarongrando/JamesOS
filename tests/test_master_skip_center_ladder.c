/* SPDX-License-Identifier: GPL-3.0-only
 * Differential stream of the master output and full master state, ladder skip off and on. */
#define DINGHY_HOST 1
#define BR_FX_MASTER_SKIP_CENTER_LADDER_TEST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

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
    int32_t audio[512];
    static const uint32_t sizes[] = {1, 16, 32, 63, 127, 256};
    br_app_init(); fm1_ms = 1000u;
    memset(&br_gf, 0, sizeof br_gf);
    br_master.fx.env_depth = 0;
    br_master.fx.filter = 64;
    br_master.fx.resonance = 0;
    br_master.fx.heat_type = BR_HEAT_BIT;
    br_master.fx.heat_amount = 22;
    br_master_fx_init();
    for (uint32_t block = 0; block < 2400; ++block) {
        const uint32_t section = (block / 100u) % 12u;
        const uint32_t n = sizes[block % (sizeof sizes / sizeof sizes[0])];
        uint32_t filter = 64u, heat = BR_HEAT_BIT, amount = 22u;
        switch (section) {
        case 0: filter = 64; heat = BR_HEAT_BIT; amount = 22; break;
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
#if BR_FX_MASTER_SKIP_CENTER_LADDER
    assert(br_master_skip_center_ladder_hits > 100u);
#endif
    return 0;
}
