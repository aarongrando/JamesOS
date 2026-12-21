/* SPDX-License-Identifier: GPL-3.0-only
 * Envelope times through the real code: br_time_samples (the time law and the
 * display), the amp envelope (br_env_*) and the mod/filter envelope
 * (br_mod_advance). Displayed time must equal measured time, the law must be
 * strictly increasing, and segment boundaries must not click. Host only. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <math.h>
#include <stdio.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { ++failures; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* Measured segment end must equal the displayed (law) time within 2%, and
 * within one sample when the segment is short. */
static int time_ok(uint32_t measured, uint32_t displayed)
{
    uint32_t d = measured > displayed ? measured - displayed : displayed - measured;
    return d <= 1u || d * 50u <= displayed;
}

static double ms(uint32_t samples) { return samples * 1000.0 / FS; }

/* ---- amp envelope ------------------------------------------------------ */
static br_env_t *amp_env;
static br_sound_t amp_sound;
static uint32_t amp_clock;       /* samples since last refresh */
static uint32_t max_step;        /* largest |level step| since reset */

static void amp_start(uint32_t keep)
{
    static br_env_t env;
    amp_env = &env;
    br_env_start_state(amp_env, 60u, 127u, &amp_sound, keep);
    amp_clock = 0u;
}

static void amp_off(void)
{
    amp_env->stage = BR_ENV_RELEASE;
    amp_env->release_start = amp_env->amp;
    amp_clock = 0u;          /* a note-off lands between blocks */
}

static uint32_t amp_tick(void)
{
    uint32_t before = amp_env->amp, step;
    if (!amp_clock) br_env_refresh(amp_env, &amp_sound, 1u);
    amp_clock = (amp_clock + 1u) % BR_BLOCK;
    br_env_advance(amp_env);
    step = before > amp_env->amp ? before - amp_env->amp : amp_env->amp - before;
    if (step > max_step) max_step = step;
    return step;
}

static void amp_sound_set(uint32_t a, uint32_t d, uint32_t s, uint32_t r)
{
    memset(&amp_sound, 0, sizeof amp_sound);
    amp_sound.attack = a; amp_sound.decay = d; amp_sound.sustain = s; amp_sound.release = r;
    amp_sound.level = 127u;
}

/* Samples spent in the stage; the level at the end and the time to -60 dB. */
static uint32_t amp_stage(uint32_t stage, uint32_t *db60)
{
    uint32_t n = 0u;
    if (db60) *db60 = 0u;
    while (amp_env->stage == stage && n < 10u * FS * 60u) {
        amp_tick(); ++n;
        if (db60 && !*db60 && amp_env->amp <= 33u) *db60 = n;
    }
    return n;
}

static uint32_t amp_attack(uint32_t v) { amp_sound_set(v, 0u, 127u, 0u); amp_start(0u); return amp_stage(BR_ENV_ATTACK, 0); }
static uint32_t amp_decay(uint32_t v, uint32_t *db60)
{
    amp_sound_set(0u, v, 0u, 0u); amp_start(0u);
    amp_stage(BR_ENV_ATTACK, 0);
    uint32_t n = amp_stage(BR_ENV_DECAY, db60);
    CHECK(amp_env->amp == 0u && amp_env->stage == BR_ENV_SUSTAIN, "amp decay %u does not land on sustain", v);
    return n;
}
static uint32_t amp_release(uint32_t v, uint32_t sustain, uint32_t *db60)
{
    amp_sound_set(0u, 0u, sustain, v); amp_start(0u);
    while (amp_env->stage != BR_ENV_SUSTAIN) amp_tick();
    amp_off();
    uint32_t n = amp_stage(BR_ENV_RELEASE, db60);
    CHECK(amp_env->amp == 0u && amp_env->stage == BR_ENV_OFF, "amp release %u does not land on zero", v);
    return n;
}

/* ---- mod / filter envelope ---------------------------------------------- */
static br_mod_config_t mod_config;
static br_mod_state_t mod_state;
static void mod_advance(uint32_t n)
{
    br_mod_advance(&mod_state, &mod_config, n);
}
static void mod_set(uint32_t a, uint32_t d, uint32_t s, uint32_t r)
{
    br_fx_config_t fx;
    br_module_defaults(&mod_config, &fx);
    mod_config.attack = a; mod_config.decay = d; mod_config.sustain = s; mod_config.release = r;
    mod_config.loop = 0u; mod_config.retrigger = 1u;
    br_mod_init(&mod_state, 1u);
    br_mod_note_on(&mod_state, &mod_config, 60u, 100u);
}
static uint32_t mod_stage(uint32_t stage)
{
    uint32_t n = 0u;
    while (mod_state.stage == stage && n < 10u * FS * 60u) { mod_advance(1u); ++n; }
    return n;
}
static uint32_t mod_attack(uint32_t v) { mod_set(v, 0u, 127u, 0u); return mod_stage(BR_MOD_ENV_ATTACK); }
static uint32_t mod_decay(uint32_t v)
{
    mod_set(0u, v, 0u, 0u); mod_stage(BR_MOD_ENV_ATTACK);
    uint32_t n = mod_stage(BR_MOD_ENV_DECAY);
    CHECK(mod_state.env == 0u && mod_state.stage == BR_MOD_ENV_SUSTAIN, "mod decay %u end", v);
    return n;
}
static uint32_t mod_release(uint32_t v, uint32_t sustain)
{
    mod_set(0u, 0u, sustain, v);
    while (mod_state.stage != BR_MOD_ENV_SUSTAIN) mod_advance(1u);
    br_mod_note_off(&mod_state);
    uint32_t n = mod_stage(BR_MOD_ENV_RELEASE);
    CHECK(mod_state.env == 0u && mod_state.stage == BR_MOD_ENV_OFF, "mod release %u end", v);
    return n;
}

/* Whole-block advance must equal sample-by-sample advance. */
static void mod_block_equivalence(uint32_t a, uint32_t d, uint32_t s, uint32_t r, uint32_t loop)
{
    br_mod_state_t one, block;
    uint32_t i, k;
    mod_set(a, d, s, r); mod_config.loop = loop;
    one = block = mod_state;
    for (k = 0u; k < 400u; ++k) {
        if (k == 200u) { br_mod_note_off(&one); br_mod_note_off(&block); }
        mod_state = one; for (i = 0u; i < BR_BLOCK; ++i) mod_advance(1u); one = mod_state;
        mod_state = block; mod_advance(BR_BLOCK); block = mod_state;
        if (one.env != block.env || one.stage != block.stage || one.env_pos != block.env_pos) {
            CHECK(0, "mod block advance differs a=%u d=%u s=%u r=%u loop=%u block %u: %u/%u vs %u/%u",
                  a, d, s, r, loop, k, one.env, one.stage, block.env, block.stage);
            return;
        }
    }
}

/* Parse the display text back to samples (it shows three significant digits). */
static double text_ms(uint32_t samples, char *text)
{
    double v;
    text[0] = 0;
    br_env_time_text(text, samples);
    v = atof(text);
    return strstr(text, "MS") ? v : v * 1000.0;
}

/* The gate can expire during a velocity ramp or on the exact sample
 * landing on a target. Compare both amplitude and low-pass state. */
static void check_lpg_spans(br_env_t start, const br_sound_t *s,
                            const int32_t *input, uint32_t n, uint32_t calibration)
{
    static const uint32_t gates[] = {0, 1, 8, 17, 31, 32, 33, BR_BLOCK, BR_BLOCK + 1};
    for (uint32_t g = 0; g < sizeof gates / sizeof *gates; ++g) {
        br_env_t e = start;
        e.release = 47u;
        e.lpg_gate_remaining = gates[g];
        br_env_t ref = e;
        int32_t row[BR_BLOCK], expected[BR_BLOCK];
        memcpy(row, input, sizeof row);
        memcpy(expected, input, sizeof expected);
        int32_t sum = 0, state = -12345, low = state;
        uint32_t steady = br_env_level_gain(ref.velocity, s->level, calibration);
        uint32_t full = br_env_level_gain(127u, s->level, calibration);
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t gain = steady;
            if (ref.velocity_gain_ramp_left)
                gain = (br_env_advance_velocity_gain(&ref) * full + 16384u) >> 15;
            sum += input[i];
            br_env_advance(&ref);
            int32_t x = br_lpg_sample(input[i], ref.amp, &low);
            int32_t amp_sample = (x * (int32_t)ref.amp) >> 15;
            expected[i] = br_div16129_exact((int32_t)((uint32_t)amp_sample * gain));
        }
        assert(br_env_render_lpg(&e, s, row, n, calibration, &state) == sum);
        assert(state == low);
        assert(!memcmp(&e, &ref, sizeof e));
        assert(!memcmp(row, expected, sizeof row));
    }
}

/* Exercise exact boundary samples, the ramp prefix and both gain laws.
 * A block starting in sustain folds its gains, one entering it keeps
 * the oscillator/envelope rounding before the calibrated multiply. */
static void check_synth_spans(void)
{
    static const uint32_t lengths[] = {0, 1, 31, 32, 33, BR_BLOCK};
    static const uint32_t calibration[] = {64, 278, 39};
    static const int32_t samples[] = {-32768, -32767, -8193, -1, 0, 1, 8193, 32767};
    const uint32_t step = 1u << 20, target = 1u << 30;
    br_sound_t s = {.level = 127};
    for (uint32_t stage = BR_ENV_ATTACK; stage <= BR_ENV_RELEASE; ++stage)
    for (uint32_t k = 0; k < sizeof lengths / sizeof *lengths; ++k)
    for (uint32_t c = 0; c < sizeof calibration / sizeof *calibration; ++c)
    for (uint32_t ramp = 0; ramp <= 32; ramp += 32)
    for (int edge = -1; edge <= 1; ++edge) {
        uint32_t n = lengths[k];
        /* The short attack also reaches sustain within the long block. */
        uint32_t cut = c == 2u && n > 33u ? 17u : (n ? n : 1u);
        uint32_t distance = step * cut + edge;
        br_env_t e = {.stage = stage, .velocity = 127, .attack_step = step,
                      .decay_step = step, .release_step = step, .decay_target = target,
                      .sustain = br_env_level(target), .velocity_gain_ramp_left = ramp,
                      .velocity_gain_step = 1024, .velocity_gain_target_q15 = 32768};
        if (stage == BR_ENV_ATTACK && c == 2u) e.decay_step = 1u << 24;
        e.pos = stage == BR_ENV_ATTACK ? (32767u << 16) - distance :
                stage == BR_ENV_DECAY ? target + distance :
                stage == BR_ENV_SUSTAIN ? target : distance;
        e.amp = stage == BR_ENV_ATTACK ? e.pos >> 16 : br_env_level(e.pos);
        br_env_t ref = e;
        int32_t row[BR_BLOCK], expected[BR_BLOCK];
        for (uint32_t i = 0; i < BR_BLOCK; ++i) row[i] = expected[i] = samples[i & 7u];
        check_lpg_spans(e, &s, row, n, calibration[c]);
        uint32_t full = (32768u * calibration[c] + 32u) >> 6;
        uint32_t gain = full;
        int32_t mul = 1;
        while (gain > 32768u) { gain >>= 1; mul *= 2; }
        uint32_t folded = br_filter_mul_q15((int32_t)e.amp, gain);
        uint32_t prefix = n < ramp ? n : ramp;
        int32_t sum = 0;
        for (uint32_t i = 0; i < prefix; ++i) {
            int32_t x = expected[i];
            sum += x;
            br_env_advance(&ref);
            int32_t velocity = (int32_t)br_env_advance_velocity_gain(&ref);
            uint32_t ramp_gain = br_filter_mul_q15(velocity, full);
            expected[i] = br_filter_mul_q15((x * (int32_t)ref.amp) >> 15, ramp_gain);
        }
        for (uint32_t i = prefix; i < n; ++i) {
            int32_t x = expected[i];
            sum += x;
            br_env_advance(&ref);
            expected[i] = (stage == BR_ENV_SUSTAIN ? br_filter_mul_q15(x, folded) :
                br_filter_mul_q15((x * (int32_t)ref.amp) >> 15, gain)) * mul;
        }
        assert(br_env_render_synth(&e, &s, row, n, calibration[c]) == sum);
        assert(!memcmp(&e, &ref, sizeof e));
        assert(!memcmp(row, expected, sizeof row));
    }
}

/* The kit and its compressor key must follow the scalar envelope exactly.
 * Force the last frame just before, on and beyond a stage boundary. */
static void check_kit_fall(void)
{
    static const int32_t key_edges[] = {-131068, 131068, -65537, 65536, -1, 0, 1};
    static const int32_t samples[] = {-32768, -32767, -1, 0, 1, 32767};
    /* Every remainder on both sides of zero and at the signed limits. */
    for (int32_t r = 0; r < 32768; ++r) {
        int32_t inputs[] = {INT32_MIN + r, -1 - r, r, INT32_MAX - r};
        for (unsigned i = 0; i < sizeof inputs / sizeof *inputs; ++i)
            assert(br_kit_full_gain(inputs[i]) == (int64_t)inputs[i] * 32767 / 32768);
    }
    for (uint32_t amp = 0; amp <= 32767u; ++amp) {
        for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i)
            assert(br_kit_sample_gain(samples[i], amp) == br_filter_mul_q15(samples[i], amp));
        for (unsigned i = 0; i < sizeof key_edges / sizeof *key_edges; ++i)
            assert(br_kit_key_gain(key_edges[i], amp) == br_filter_mul_q15(key_edges[i], amp));
    }
    const uint32_t p = BR_DRUM_PART, step = 1u << 20;
    br_sound_t *s = &br_effective_sound[p];
    *s = (br_sound_t){.filter = 64u, .decay = 64u, .release = 64u, .sustain = 32u};
    br_mode[p] = 4u;
    for (uint32_t release = 0u; release <= 1u; ++release)
    for (int edge = -1; edge <= 1; ++edge) {
        int32_t row[BR_BLOCK], key[BR_BLOCK], expected[BR_BLOCK], detector[BR_BLOCK];
        br_env_t e = {0};
        br_env_start_state(&e, 60u, 127u, s, 0u);
        br_env_refresh(&e, s, 0u);
        e.stage = release ? BR_ENV_RELEASE : BR_ENV_DECAY;
        e.release_start = e.release_step_start = 32767u;
        e.decay_step = e.release_step = step;
        e.pos = (release ? 0u : e.decay_target) + step * BR_BLOCK + edge;
        e.amp = br_env_level(e.pos);
        br_env[p] = e;
        assert(br_env_fall_step(&e, BR_BLOCK) == (edge > 0 ? step : 0u));
        for (uint32_t i = 0; i < BR_BLOCK; ++i) {
            br_env_advance(&e);
            row[i] = (int32_t)i * 178 - 25000;
            key[i] = i < sizeof key_edges / sizeof *key_edges ?
                key_edges[i] : 23000 - (int32_t)i * 151;
            expected[i] = br_filter_mul_q15(row[i], e.amp);
            detector[i] = br_filter_mul_q15(key[i], e.amp);
        }
        /* Both neutral positions must preserve the same restart sample
         * and filter state as a full pass over the post-envelope kit. */
        s->filter = release ? 63u : 64u;
        memset(&br_filter[p], 0, sizeof br_filter[p]);
        br_filter[p].low = -12345;
        br_filter[p].band = 567;
        br_filter_t reference = br_filter[p];
        reference.band = 0;
        br_filter_block(&reference, expected, BR_BLOCK, s->filter, 0);
        br_engine_post_part_row(p, row, key, BR_BLOCK);
        assert(!memcmp(&br_filter[p], &reference, sizeof reference));
        assert(!memcmp(row, expected, sizeof row));
        assert(!memcmp(key, detector, sizeof key));
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        /* The host kit has no sounding lanes. Post-processing retires
         * its envelope after applying the last sample to both rows. */
        if (br_plaits_kit_pair_quiet(p)) { e.stage = BR_ENV_OFF; e.amp = 0u; }
#endif
        assert(!memcmp(&e, &br_env[p], sizeof e));
    }
    br_env_t fast = {.stage = BR_ENV_RELEASE, .pos = 1u << 30, .release_step = 1u << 26};
    assert(!br_env_fall_step(&fast, BR_BLOCK));  /* step * frames wraps in 32 bits */
    fast.release_step = step;
    fast.lpg_gate_remaining = 1u;
    assert(!br_env_fall_step(&fast, BR_BLOCK));
}

int main(void)
{
    static const uint32_t knobs[] = {0, 8, 16, 32, 48, 64, 80, 96, 112, 120, 127};
    uint32_t v, k, curve;
    char text[24];
    printf("FS=%u\n", (unsigned)FS);

    /* Every Q15 level must map to the exact integer square root. */
    for (v = 0u; v <= 32767u; ++v) {
        uint32_t pos = br_env_pos(v);
        uint64_t root = pos >> 15, value = v << 17;
        CHECK(!(pos & 32767u) && root * root <= value && (root + 1u) * (root + 1u) > value,
              "integer square root at level %u", v);
    }

    /* Time law: strictly increasing, endpoints, display text within 1%. */
    for (curve = 0u; curve < 2u; ++curve) {
        double t0 = curve ? 1.0 : 0.5, tmax = curve ? 12000.0 : 5000.0;
        for (v = 0u; v < 128u; ++v) {
            uint32_t t = br_time_samples(v, curve);
            double exact = t0 * pow(tmax / t0, v / 127.0) * FS / 1000.0;
            CHECK(fabs(t - exact) <= 0.5 + exact * 0.001, "law curve %u v %u: %u vs %.1f", curve, v, t, exact);
            if (v) CHECK(t > br_time_samples(v - 1u, curve), "law curve %u not increasing at %u", curve, v);
            double shown = text_ms(t, text);
            CHECK(fabs(shown - ms(t)) <= ms(t) * 0.01, "text %s vs %.3f ms", text, ms(t));
            if (v) {
                char prev[24];
                text_ms(br_time_samples(v - 1u, curve), prev);
                CHECK(strcmp(prev, text) != 0, "display repeats %s at curve %u v %u", text, curve, v);
            }
        }
    }

    printf("knob | ATTACK shown  amp  mod | DECAY shown  amp  mod  amp-60dB | RELEASE shown  amp  mod  amp-60dB  (ms)\n");
    for (k = 0u; k < sizeof knobs / sizeof knobs[0]; ++k) {
        uint32_t ta, td, tr, a1, a2, d1, d2, r1, r2, d60, r60;
        char sa[24], sd[24];
        v = knobs[k];
        ta = br_time_samples(v, 0u); td = tr = br_time_samples(v, 1u);
        a1 = amp_attack(v); a2 = mod_attack(v);
        d1 = amp_decay(v, &d60); d2 = mod_decay(v);
        r1 = amp_release(v, 127u, &r60); r2 = mod_release(v, 127u);
        text_ms(ta, sa); text_ms(td, sd);
        printf("%4u | %8s %7.2f %7.2f | %8s %8.2f %8.2f %8.2f | %8s %8.2f %8.2f %8.2f\n", v,
               sa, ms(a1), ms(a2), sd, ms(d1), ms(d2), ms(d60), sd, ms(r1), ms(r2), ms(r60));
        CHECK(time_ok(a1, ta) && time_ok(a2, ta), "attack %u: %u %u vs %u", v, a1, a2, ta);
        CHECK(time_ok(d1, td) && time_ok(d2, td), "decay %u: %u %u vs %u", v, d1, d2, td);
        CHECK(time_ok(r1, tr) && time_ok(r2, tr), "release %u: %u %u vs %u", v, r1, r2, tr);
    }
    /* Every value, both envelopes: measured equals the law (strictly increasing). */
    for (v = 0u; v < 128u; ++v) {
        uint32_t ta = br_time_samples(v, 0u), tdr = br_time_samples(v, 1u);
        CHECK(time_ok(amp_attack(v), ta) && time_ok(mod_attack(v), ta), "attack %u", v);
        CHECK(time_ok(amp_decay(v, 0), tdr) && time_ok(mod_decay(v), tdr), "decay %u", v);
        CHECK(time_ok(amp_release(v, 127u, 0), tdr) && time_ok(mod_release(v, 127u), tdr), "release %u", v);
    }

    /* LPG changes only the amp release: test its endpoints, a typical value,
     * several starting levels and the actual label shown on the amp page. */
    {
        static const uint32_t values[] = {0u, 75u, 127u};
        static const uint32_t levels[] = {32u, 64u, 127u};
        br_ui.part = 0u; br_ui.page = BR_PAGE_ENV; br_ui.screen[BR_PAGE_ENV] = 0u;
        br_part[0].sound.amp_mode = 1u;
        for (k = 0u; k < sizeof values / sizeof values[0]; ++k) {
            uint32_t expected = br_lpg_release_samples();
            char shown[24], wanted[24];
            br_part[0].sound.release = values[k];
            br_control_t c = br_control(3u);
            br_control_text(3u, &c, shown); br_env_time_text(wanted, expected);
            CHECK(!c.label[0], "LPG amp release control is inactive");
            for (uint32_t j = 0u; j < sizeof levels / sizeof levels[0]; ++j) {
                uint32_t first, n;
                amp_sound_set(0u, 0u, levels[j], values[k]); amp_sound.amp_mode = 1u;
                amp_start(0u); while (amp_env->stage != BR_ENV_SUSTAIN) amp_tick();
                amp_off(); max_step = 0u; first = amp_tick();
                n = 1u + amp_stage(BR_ENV_RELEASE, 0);
                CHECK(time_ok(n, expected), "LPG release %u sustain %u: %u vs %u", values[k], levels[j], n, expected);
                CHECK(first <= max_step, "LPG release %u begins with a discontinuity", values[k]);
                CHECK(amp_env->stage == BR_ENV_OFF && !amp_env->amp, "LPG release reaches silence");
            }
        }
        /* Switching modes during a release refreshes its cached duration. */
        amp_sound_set(0u, 0u, 127u, 75u); amp_start(0u);
        while (amp_env->stage != BR_ENV_SUSTAIN) amp_tick();
        amp_off(); amp_tick(); amp_sound.amp_mode = 1u; br_env_refresh(amp_env, &amp_sound, 1u);
        CHECK(amp_env->release == br_lpg_release_samples(), "LPG mode refreshes release duration");
        amp_sound.amp_mode = 0u; br_env_refresh(amp_env, &amp_sound, 1u);
        CHECK(amp_env->release == br_time_samples(75u, 1u), "envelope mode restores release duration");
        br_part[0].sound.amp_mode = 0u;
    }

    printf("release from sustain (constant time): knob  S=32  S=64  S=127 (amp ms / mod ms)\n");
    for (k = 0u; k < sizeof knobs / sizeof knobs[0]; k += 2u) {
        uint32_t s32, s64, s127, t = br_time_samples(knobs[k], 1u);
        v = knobs[k];
        s32 = amp_release(v, 32u, 0); s64 = amp_release(v, 64u, 0); s127 = amp_release(v, 127u, 0);
        printf("%4u  %9.2f %9.2f %9.2f / %9.2f %9.2f %9.2f\n", v, ms(s32), ms(s64), ms(s127),
               ms(mod_release(v, 32u)), ms(mod_release(v, 64u)), ms(mod_release(v, 127u)));
        CHECK(time_ok(s32, t) && time_ok(s64, t), "release from sustain %u", v);
    }

    /* Clicks: the step at a boundary is no larger than the largest steady step
     * of the faster adjoining segment (+1 LSB for the x^2 rounding). */
    {
        static const uint32_t pairs[][4] = {{0, 0, 64, 0}, {0, 30, 64, 20}, {20, 0, 0, 40},
                                            {40, 40, 100, 40}, {127, 127, 32, 127}, {10, 90, 64, 60}};
        uint32_t worst = 0u;
        for (k = 0u; k < sizeof pairs / sizeof pairs[0]; ++k) {
            const uint32_t *p = pairs[k];
            uint32_t sa, sd, sr, b, half;
            amp_sound_set(p[0], p[1], p[2], p[3]);
            /* steady steps of each segment on its own */
            amp_start(0u); max_step = 0u; amp_stage(BR_ENV_ATTACK, 0); sa = max_step;
            max_step = 0u; amp_stage(BR_ENV_DECAY, 0); sd = max_step;
            amp_off(); max_step = 0u; amp_stage(BR_ENV_RELEASE, 0); sr = max_step;
            /* attack -> decay */
            amp_start(0u);
            while (amp_env->stage == BR_ENV_ATTACK) amp_tick();
            b = amp_tick();
            CHECK(b <= (sa > sd ? sa : sd) + 1u, "attack->decay click %u (%u %u)", b, sa, sd);
            if (b > worst) worst = b;
            /* decay -> sustain */
            while (amp_env->stage == BR_ENV_DECAY) b = amp_tick();
            CHECK(b <= sd + 1u, "decay->sustain click %u (%u)", b, sd);
            /* note-off from sustain */
            amp_off(); b = amp_tick();
            CHECK(b <= sr + 1u, "note-off click %u (%u)", b, sr);
            /* retrigger half-way through release */
            half = amp_release(p[3], p[2], 0) / 2u;
            amp_sound_set(p[0], p[1], p[2], p[3]);
            amp_start(0u); while (amp_env->stage != BR_ENV_SUSTAIN) amp_tick();
            amp_off(); for (v = 0u; v < half; ++v) amp_tick();
            amp_start(1u); b = amp_tick();
            CHECK(b <= (sa > sr ? sa : sr) + 1u, "retrigger click %u (%u %u)", b, sa, sr);
            /* note-off during attack */
            amp_start(0u); for (v = 0u; v < br_time_samples(p[0], 0u) / 2u; ++v) amp_tick();
            amp_off(); b = amp_tick();
            CHECK(b <= (sa > sr ? sa : sr) + 1u, "attack note-off click %u (%u %u)", b, sa, sr);
        }
        printf("click check passed for %u envelopes (largest attack->decay step %u LSB)\n",
               (unsigned)(sizeof pairs / sizeof pairs[0]), worst);
    }

    check_kit_fall();
    check_synth_spans();
    mod_block_equivalence(0, 0, 64, 0, 0);
    mod_block_equivalence(0, 0, 127, 0, 1);  /* several loops per block */
    mod_block_equivalence(40, 60, 64, 50, 0);
    mod_block_equivalence(10, 20, 30, 40, 1);
    mod_block_equivalence(90, 90, 127, 90, 0);
    mod_block_equivalence(5, 70, 0, 5, 1);

    if (failures) { printf("envelope times: %d failures\n", failures); return 1; }
    printf("envelope times: all checks passed\n");
    return 0;
}
