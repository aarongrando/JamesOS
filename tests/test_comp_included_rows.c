/* Full finish-path differential fixture. run_comp_included_rows.py compares
 * default and hoisted-row variants over output and persistent comp state. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <stdint.h>
#include <stdio.h>

static uint64_t hash = UINT64_C(1469598103934665603);
static uint32_t rng = 0x12345678u;
static uint32_t random32(void) { rng = rng * 1664525u + 1013904223u; return rng; }
static void word(uint32_t v) {
    for (unsigned b = 0; b < 4; ++b) { hash ^= (v >> (b * 8u)) & 255u; hash *= UINT64_C(1099511628211); }
}
static void compressor_state(void) {
    word((uint32_t)br_comp_envelope); word(br_comp_hold_left);
    word(br_comp_gain_q15); word(br_comp_reduction_q15);
    word(br_comp_gain_target_from_q15); word(br_comp_gain_target_to_q15);
    word(br_comp_gain_target_phase); word(br_comp_gain_target_valid); word(br_comp_gain_target_reseed);
}
int main(void) {
    static int32_t bus[BR_PARTS][BR_BLOCK], out[BR_BLOCK * 2u];
    static const unsigned lengths[] = {1u, 8u, 63u, 64u, 127u, BR_BLOCK};
    br_app_init();
    br_fx_meter_enable(0u);
    br_gr_run = 0u;
    /* Repeatedly change sources and controls without resetting the detector:
     * OFF/ALL, every synth and drum key, and invalid protected-part fallback. */
    for (uint32_t block = 0; block < 540u; ++block) {
        br_compressor_config_t c = BR_COMP_DEFAULTS;
        const uint32_t source = block % BR_COMP_SOURCE_COUNT;
        uint32_t n = lengths[(block / BR_COMP_SOURCE_COUNT) % (sizeof lengths / sizeof lengths[0])];
        c.source = source; c.threshold = (block * 17u) % 128u; c.ratio = (block * 11u) % 128u;
        c.attack = (block * 7u) % 128u; c.release = (block * 13u) % 128u;
        c.hold = (block * 19u) % 128u; c.makeup = (block * 29u) % 128u;
        c.mix = (block % 7u == 0u) ? 0u : 127u;
        br_comp_snapshot(&c, 2u * (block + 1u));
        br_fx_comp_key_part = source == BR_COMP_ALL ? BR_PARTS : br_comp_source_part(source);
        if (source >= BR_COMP_TRACK_1 && block % 4u == 0u) br_fx_comp_key_part = BR_PARTS + 7u;
        ++br_fx_block_seq;
        for (unsigned p = 0; p < BR_PARTS; ++p) {
            br_fx_track_silent_seq[p] = br_fx_block_seq - 1u;
            br_fx_job_kit[p] = p == BR_DRUM_PART;
            for (unsigned i = 0; i < BR_BLOCK; ++i) {
                bus[p][i] = (int32_t)(random32() % 140001u) - 70000;
                int32_t key = (int32_t)(random32() % 140001u) - 70000;
                if (br_fx_job_kit[p]) br_comp_key_row(p)[i] = key;
                br_fx_track_stereo[p][i][0] = (int32_t)(random32() % 140001u) - 70000;
                br_fx_track_stereo[p][i][1] = (int32_t)(random32() % 140001u) - 70000;
            }
        }
        for (unsigned i = 0; i < BR_BLOCK * 2u; ++i) out[i] = (int32_t)(random32() % 201u) - 100;
        br_fx_finish_block(bus, out, n, !br_comp_bypassed(), 0u);
        for (unsigned i = 0; i < BR_BLOCK * 2u; ++i) word((uint32_t)out[i]);
        compressor_state();
    }
    printf("%016llx\n", (unsigned long long)hash);
    return 0;
}
