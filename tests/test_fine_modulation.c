/* SPDX-License-Identifier: GPL-3.0-only
 * A modulated control keeps the fraction of a knob step that rounding drops, for the values that can use it:
 * a track's TIMBRE, MORPH and HARMONICS (into the engine's Q15 controls), a track's filter and the global filter
 * (between two positions of the cutoff table). With no modulation every value is what it was.
 * Host only; never touches hardware. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t checks;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static uint32_t *field(br_sound_t *s, uint32_t which)
{
    return which == BR_FINE_TIMBRE ? &s->timbre : which == BR_FINE_COLOR ? &s->color :
           which == BR_FINE_HARMONICS ? &s->plaits_harmonics : &s->filter;
}

/* The slowest LFO at full depth into one target, block by block over a whole cycle: the rounded value moves a
 * whole step at a time, the value with its fraction by under a seventh of a step. */
static void slow_lfo(uint32_t which, uint32_t target)
{
    br_mod_config_t cfg; br_fx_config_t fx, fxout; br_mod_state_t st;
    br_sound_t base, out; int32_t pitch, prev = 0, worst = 0, worst_whole = 0, prev_whole = 0;
    uint32_t blocks = 50u * FM1_AUDIO_RATE_HZ / BR_BLOCK + 2u, seen_fraction = 0u;
    br_module_defaults(&cfg, &fx);
    br_preset_sound(BR_FIRST_PLAITS, &base);
    *field(&base, which) = 64u;
    base.timbre_mod = base.morph_mod = 64u; base.harmonics_mod = 0u;
    cfg.lfo[0].rate = 0u; cfg.lfo[0].wave = BR_WAVE_SINE; cfg.lfo[0].depth = 127u; cfg.lfo[0].target = target;
    br_mod_init(&st, 1u);
    CHECK(br_mod_target_supported(base.preset, target));
    for (uint32_t b = 0u; b < blocks; ++b) {
        br_mod_advance(&st, &cfg, BR_BLOCK);
        br_mod_effective(&st, &cfg, &base, &fx, 0, &out, &fxout, &pitch);
        int32_t whole = (int32_t)*field(&out, which), fine = st.fine[which], x = whole * 256 + fine;
        CHECK(whole >= 0 && whole <= 127 && fine >= -128 && fine <= 127 && x >= 0 && x <= 127 * 256);
        for (uint32_t k = 0u; k < 4u; ++k) if (k != which) CHECK(st.fine[k] == 0);
        if (fine) seen_fraction = 1u;
        if (b) {
            if (abs(x - prev) > worst) worst = abs(x - prev);
            if (abs(whole - prev_whole) > worst_whole) worst_whole = abs(whole - prev_whole);
        }
        prev = x; prev_whole = whole;
    }
    printf("target %u: largest move per block %d/256 of a step with the fraction, %d step(s) rounded\n",
           target, worst, worst_whole);
    CHECK(seen_fraction && worst_whole == 1 && worst <= 36);
    /* no modulation: the stored value, no fraction */
    cfg.lfo[0].depth = 0u;
    br_mod_effective(&st, &cfg, &base, &fx, 0, &out, &fxout, &pitch);
    CHECK(*field(&out, which) == 64u && st.fine[which] == 0);
}

int main(void)
{
    slow_lfo(BR_FINE_TIMBRE, BR_TARGET_TIMBRE);
    slow_lfo(BR_FINE_COLOR, BR_TARGET_COLOR);
    slow_lfo(BR_FINE_HARMONICS, BR_TARGET_HARMONICS);
    slow_lfo(BR_FINE_FILTER, BR_TARGET_FILTER);

    /* The rounding itself: value + fine/256 is the clamped sum, and the value is the one br_mod_u7 gives. */
    for (uint32_t base = 0u; base <= 127u; base += 7u)
        for (int32_t delta = -40000; delta <= 40000; delta += 37) {
            uint32_t a = base, b = base;
            int32_t fine = br_mod_u7_fine(&a, delta), x = (int32_t)base * 256 + delta;
            br_mod_u7(&b, delta);
            x = x < 0 ? 0 : x > 127 * 256 ? 127 * 256 : x;
            CHECK(a == b && (int32_t)a * 256 + fine == x);
        }

    /* The engine's control: fraction 0 is the exact scale; the scale never falls as the value rises, and the
     * seam between two steps is closed to a hundredth of a step. */
    {
        uint32_t last = 0u;
        for (uint32_t v = 0u; v <= 127u; ++v) {
            CHECK(br_scale_7bit_q15_fine(v, 0) == br_scale_7bit_q15_exact(v));
            for (int32_t f = -128; f <= 127; ++f) {
                uint32_t q = br_scale_7bit_q15_fine(v, f);
                CHECK(q <= 32767u && q >= last && q - last <= 3u);
                last = q;
            }
        }
        CHECK(br_scale_7bit_q15_fine(0u, -128) == 0u && br_scale_7bit_q15_fine(127u, 127) == 32767u);
    }

    /* The cutoff between two table positions: fraction 0 is the table; rising all the way; no jump at a seam. */
    for (uint32_t t = 0u; t < 2u; ++t) {
        const int32_t *table = t ? br_filter_hp_g : br_filter_ladder_g;
        int32_t last = 0;
        for (uint32_t i = 0u; i < 63u; ++i) {
            CHECK(br_filter_target_fine(table, i, 0) == table[i]);
            for (int32_t f = -128; f <= 127; ++f) {
                int32_t g = br_filter_target_fine(table, i, f);
                CHECK(g >= last);
                if (i && f == -128) CHECK(g - last <= (table[i] - table[i - 1u]) / 64);
                if (!i && f < 0) CHECK(g == table[0]);
                if (i == 62u && f > 0) CHECK(g == table[62]);
                last = g;
            }
        }
    }

    /* A track filter swept slowly through four positions, a 32nd of a position per block: with the fraction the
     * coefficient moves by under 1 % a block; rounded, it lurches by several per cent at each new position. The
     * plain 0..127 control gives the output it always gave (the block and sample functions still agree). */
    for (uint32_t hp = 0u; hp < 2u; ++hp) {
        br_filter_t fine_f, whole_f, ref;
        double worst_fine = 0.0, worst_whole = 0.0;
        uint32_t seed = 12345u, start = hp ? 95u : 30u;
        br_filter_init(&fine_f); br_filter_init(&whole_f); br_filter_init(&ref);
        for (uint32_t b = 0u; b < 60u + 4u * 32u; ++b) {
            int32_t row[BR_BLOCK], row2[BR_BLOCK], row3[BR_BLOCK];
            uint32_t pos_q8 = start * 256u + (b < 60u ? 0u : (b - 60u) * 8u), whole = (pos_q8 + 128u) >> 8;
            int32_t fine = (int32_t)pos_q8 - (int32_t)(whole << 8), g0 = fine_f.ladder_g, g1 = whole_f.ladder_g;
            for (uint32_t i = 0u; i < BR_BLOCK; ++i) {
                seed = seed * 1664525u + 1013904223u;
                row[i] = row2[i] = row3[i] = (int32_t)(seed >> 17) - 16384;
            }
            br_filter_block(&fine_f, row, BR_BLOCK, BR_FILTER_FINE(whole, fine), 40u);
            br_filter_block(&whole_f, row2, BR_BLOCK, whole, 40u);
            for (uint32_t i = 0u; i < BR_BLOCK; ++i) row3[i] = br_filter_process_controls(&ref, row3[i], whole, 40u, 0u, 60u);
            CHECK(!memcmp(row2, row3, sizeof row2));
            if (b > 60u) {
                double a = fabs((double)fine_f.ladder_g - g0) / g0, w = fabs((double)whole_f.ladder_g - g1) / g1;
                if (a > worst_fine) worst_fine = a;
                if (w > worst_whole) worst_whole = w;
            }
        }
        printf("%s sweep: coefficient moves at most %.2f %% a block with the fraction, %.2f %% rounded\n",
               hp ? "high-pass" : "low-pass", worst_fine * 100.0, worst_whole * 100.0);
        CHECK(worst_fine < 0.01 && worst_whole > 0.03);
    }

    /* The global filter: the GLOBAL LFO at its slowest and full depth. Position and fraction together move by
     * under a seventh of a position a block; with the LFO off the position is the knob's and the fraction 0. */
    {
        int32_t prev = 0, worst = 0;
        uint32_t seen = 0u;
        br_app_init(); fm1_ms = 1000u; memset(&br_gf, 0, sizeof br_gf); br_gf_kick = 0u;
        br_master.revision++; br_master.fx.filter = 40u; br_master.fx.env_depth = 0;
        RING_PUBLISH(); br_master.revision++;
        br_master_snapshot_ram(); br_master_apply_lfo(); br_gf_apply(BR_BLOCK);
        CHECK(br_master_cached.filter == 40u && br_master_filter_fine == 0);
        br_master.global_lfo.target = BR_GLOBAL_TARGET_FILTER; br_master.global_lfo.depth = 127u;
        br_master.global_lfo.rate = 0u; br_master.global_lfo.wave = BR_WAVE_SINE;
        for (uint32_t b = 0u; b < 50u * FM1_AUDIO_RATE_HZ / BR_BLOCK; ++b) {
            br_global_lfo_advance(BR_BLOCK);
            br_master_snapshot_ram(); br_master_apply_lfo(); br_gf_apply(BR_BLOCK);
            int32_t x = (int32_t)br_master_cached.filter * 256 + br_master_filter_fine;
            CHECK(br_master_cached.filter <= 127u && x >= 0 && x <= 127 * 256);
            if (br_master_filter_fine) seen = 1u;
            if (b > 2u && abs(x - prev) > worst) worst = abs(x - prev);
            prev = x;
        }
        printf("global filter: largest move per block %d/256 of a position\n", worst);
        CHECK(seen && worst <= 36);
        br_master.global_lfo.depth = 0u;
        for (uint32_t b = 0u; b < 8u; ++b) { br_master_snapshot_ram(); br_master_apply_lfo(); br_gf_apply(BR_BLOCK); }
        CHECK(br_master_cached.filter == 40u && br_master_filter_fine == 0);
    }
    printf("fine modulation: %u checks passed\n", checks);
    return 0;
}
