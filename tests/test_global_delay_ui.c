/* Delay controls use the shared track-0 settings when global delay is enabled;
 * the track sends and non-owner stored settings remain independent. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

int main(void)
{
    br_app_init();
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        uint32_t stored; uint8_t short_note;
        br_fx_delay_choice_set(3u + p, &stored, &short_note);
        br_part[p].fx.delay_engine = 0u;
        br_part[p].fx.delay_time = stored;
        br_part[p].fx.delay_feedback = 20u + p;
        br_part[p].sound.delay = 30u + p;
        br_part_pending[p].delay_short = short_note;
        br_part_pending[p].delay_tone = (uint8_t)(40u + p);
        br_part_pending[p].delay_width = (uint8_t)(50u + p);
        br_part_pending[p].delay_wow_rate = (uint8_t)(60u + p);
        br_part[p].revision = 2u;
    }
    br_ui.page = BR_PAGE_FX;
    br_ui.screen[BR_PAGE_FX] = BR_FX_DELAY;
    assert(br_fx_global_effect_page(BR_FX_REVERB));
    assert(br_fx_global_effect_page(BR_FX_DELAY));
    assert(!br_fx_global_effect_page(BR_FX_SENDS));
    /* Screen order: sends, the track's drive and modulation, then the shared delay and reverb. */
    assert(BR_FX_SENDS == 0 && BR_FX_DRIVE == 1 && BR_FX_MOD == 2 && BR_FX_DELAY == 3 && BR_FX_REVERB == 4);
    assert(br_fx_send_global(3u) && br_fx_send_global(1u) && !br_fx_send_global(0u) && !br_fx_send_global(2u));
    assert(!strcmp(br_header_title(), "FX / DELAY"));
    for (uint32_t selected = 0; selected < BR_PARTS; ++selected) {
        const uint32_t owner = 0;  /* All tracks edit the same delay. */
        br_ui.part = selected;
        for (uint32_t knob = 0; knob < 4u; ++knob) {
            uint32_t rev[BR_PARTS], send[BR_PARTS], time[BR_PARTS], feedback[BR_PARTS], engine[BR_PARTS];
            uint8_t tone[BR_PARTS], short_note[BR_PARTS], width[BR_PARTS], wow[BR_PARTS];
            for (uint32_t p = 0; p < BR_PARTS; ++p) {
                rev[p] = br_part[p].revision; send[p] = br_part[p].sound.delay;
                engine[p] = br_part[p].fx.delay_engine; time[p] = br_part[p].fx.delay_time;
                feedback[p] = br_part[p].fx.delay_feedback; short_note[p] = br_part_pending[p].delay_short;
                tone[p] = br_part_pending[p].delay_tone; width[p] = br_part_pending[p].delay_width;
                wow[p] = br_part_pending[p].delay_wow_rate;
            }
            br_control_t before = br_control(knob);
            int32_t turn = before.value == before.high ? -1 : 1;
            br_control_turn(knob, turn);
            assert(br_control(knob).value == before.value + turn);
            for (uint32_t p = 0; p < BR_PARTS; ++p) {
                assert(br_part[p].revision == rev[p] + (p == owner ? 2u : 0u));
                assert(br_part[p].sound.delay == send[p]);
                assert(br_part_pending[p].delay_width == width[p]);
                assert(br_part_pending[p].delay_wow_rate == wow[p]);
                if (p != owner) {
                    assert(br_part[p].fx.delay_engine == engine[p]);
                    assert(br_part[p].fx.delay_time == time[p]);
                    assert(br_part[p].fx.delay_feedback == feedback[p]);
                    assert(br_part_pending[p].delay_short == short_note[p]);
                    assert(br_part_pending[p].delay_tone == tone[p]);
                }
            }
        }
    }
    /* On the SENDS page, track selection always determines delay MIX. */
    br_ui.screen[BR_PAGE_FX] = BR_FX_SENDS;
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        uint32_t old = br_part[p].sound.delay;
        br_ui.part = p;
        assert(!strcmp(br_control(2u).label, "DELAY") && !strcmp(br_control(1u).label, "MODULATION"));
        assert(br_control(2u).value == (int32_t)old);   /* the third strip, beside reverb */
        br_control_turn(2u, 1);
        assert(br_part[p].sound.delay == old + 1u);
    }
    puts("global delay UI controls: ok");
    return 0;
}
