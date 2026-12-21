/* SPDX-License-Identifier: GPL-3.0-only */
/* Measure what the screen shows after the parameter routing and partial redraws.
 * Checking br_widget_phase alone misses a later override of the drawn phase. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include "hd_look.h"
#include "host_intro.h"
#include <math.h>

static void draw_fx_frame(void)
{
    uint32_t passes = 0u;
    do {
        br_draw_more = (uint8_t)br_draw_pass_with(br_draw);
        ++passes;
    } while (br_draw_more && passes < 64u);
    HD_CHECK(!br_draw_more, "incomplete FX screen");
}

/* The white glint moves with the orbit head. Read it from the final RGB565
 * screen, excluding the coloured trail and the neighbouring pictures. */
static double orbit_angle(void)
{
    int cx = 90, cy = BR_PARAM_STANDARD_BODY_Y + BR_PARAM_ICON_Y + 30;
    int xsum = 0, ysum = 0, count = 0;
    for (int y = -23; y <= 23; ++y)
        for (int x = -23; x <= 23; ++x) {
            uint16_t pixel = fb[(cy + y) * 240 + cx + x];
            if (pixel != C_WHITE) continue;
            xsum += 2 * x + 1; ysum += 2 * y + 1; ++count;
        }
    HD_CHECK(count && xsum * xsum + ysum * ysum > 400 * count * count,
             "white orbit head missing or ambiguous, count %d", count);
    return atan2((double)xsum, -(double)ysum) / 6.283185307179586;
}

static void measure(uint32_t rate, uint32_t engine, uint32_t playing)
{
    br_fx_controls_t c = {0};
    br_fx_track_t *st = &br_fx_track[0];
    int32_t in[BR_BLOCK], out[BR_BLOCK];
    uint64_t dsp_phase = 0u;
    uint32_t display_steps = 0u, previous = 0u, changed = 0u;
    double turns = 0, last = 0;
    memset(st, 0, sizeof *st);
    for (uint32_t i = 0; i < BR_BLOCK; ++i) in[i] = (i & 16u) ? 1600 : -1600;
    br_part[0].fx.mod_rate = rate;
    br_part[0].fx.mod_engine = engine;
    br_part[0].fx.mod_mix = 127u;
    br_sound_t sound = br_part[0].sound;
    br_fx_config_t config = br_part[0].fx;
    br_fx_prepare_track_controls(0u, &sound, &config, &c, 120u);
    br_playing = playing; br_quiet_part[0] = 0u;
    br_ui.redraw = 1u;
    for (uint32_t f = 0; f <= 200u; ++f) {
        if (f) {
            /* 50 ms of the actual block effect. Count unsigned advances so
             * neither a whole 10 Hz cycle nor a phase wrap is lost. */
            for (uint32_t left = FS / 20u; left;) {
                uint32_t n = left > BR_BLOCK ? BR_BLOCK : left;
                uint32_t start = st->lfo_phase;
                br_fx_stage_mod_block(st, 0u, 0u, 0u, in, n, &c, out);
                dsp_phase += (uint32_t)(st->lfo_phase - start);
                left -= n;
            }
            fm1_ms += 50u;
        }
        draw_fx_frame();
        double angle = orbit_angle();
        uint32_t phase = br_anim[1].phase;
        if (f) {
            double step = angle - last;
            uint32_t advance = (phase - previous) & 127u;
            if (step < -0.5) step += 1.0;
            if (step > 0.5) step -= 1.0;
            turns += step;
            changed += advance != 0u;
            display_steps += advance;
        }
        previous = phase; last = angle;
    }
    double hz = dsp_phase / 4294967296.0 / 10.0;
    double expected = hz > 1.0 ? 1.0 + (hz - 1.0) / 6.0 : hz;
    double phase_rate = display_steps / 1280.0;
    double rendered = turns / 10.0;
    printf("rate %3u engine %u playing %u DSP %.6f Hz expected %.6f phase %.6f rendered %.6f turns/s changes %u\n",
           rate, engine, playing, hz, expected, phase_rate, rendered, changed);
    HD_CHECK(hz > 0 && fabs(phase_rate - expected) < 0.001,
             "rate %u: expected %.5f turns/s, phase %.5f", rate, expected, phase_rate);
    HD_CHECK(fabs(rendered - expected) < 0.009,
             "rate %u: expected %.5f turns/s, drawn %.5f", rate, expected, rendered);
    HD_CHECK(changed <= 100u, "rate %u exceeded ten changes per second", rate);
}

int main(int argc, char **argv)
{
    if (argc > 1) hd_crop_dir = argv[1];
    br_app_init(); host_after_intro();
    br_ui.part = 0u; br_ui.page = BR_PAGE_FX; br_ui.screen[BR_PAGE_FX] = BR_FX_MOD;
    /* The 7-bit rate control straddles 1 Hz at 30 and 31. */
    const uint8_t rates[] = {0u, 23u, 30u, 31u, 40u, 83u, 127u};
    for (uint32_t i = 0u; i < sizeof rates; ++i) measure(rates[i], i % BR_MOD_COUNT, 1u);
    measure(127u, BR_MOD_CHORUS, 0u);  /* live playing with the sequencer stopped */
    br_playing = 0u; br_quiet_part[0] = 1u;
    fm1_ms += 100u; draw_fx_frame();
    double idle = orbit_angle();
    fm1_ms += 300u; draw_fx_frame();
    HD_CHECK(orbit_angle() == idle, "the idle FX picture keeps moving");
    return hd_finish("FX MOD RATE orbit measured from rendered frames");
}
