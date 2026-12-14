/* Global-delay ring ownership in the real chord allocator; host only. */
#define POLY_UI_HOST_TEST 1
#include "poly_ui_host.h"
#include <assert.h>
#include <stdio.h>
#if !BR_FX_GLOBAL_DELAY || !BR_CHORD_VOICE
#error "requires global delay and chord voices"
#endif

int main(void)
{
    uint32_t wait;
    br_app_init();
    br_playing = 1u;
    br_punch_effect = 0u;
    memset(br_effective_sound, 0, sizeof br_effective_sound);
    assert(!br_fx_delay_lent && br_fx_delay_free(0u));
    for (uint32_t p = 0; p < BR_PARTS; ++p) {
        br_effective_sound[p].delay = 1u;
        assert(br_chord_delay_send_requested(0u));
        assert(!br_fx_delay_free(0u));
        for (uint32_t q = 1u; q < BR_PARTS; ++q) {
            assert(!br_chord_delay_send_requested(q));
            assert(br_fx_delay_free(q));
        }
        br_effective_sound[p].delay = 0u;
    }
    br_gd_run = 1u;
    assert(!br_fx_delay_free(0u)); /* a tail blocks a free loan without sends */
    br_gd_run = 0u;
    for (uint32_t q = 1u; q < BR_PARTS; ++q) {
        br_chord_voice_t *c = &br_chord_voice[BR_CHORD_DELAY_VOICE + q];
        br_effective_sound[q].delay = 100u;
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE + q, 0u, 0u, &wait));
        assert(wait == 2u && c->lend_delay == q && !c->delay_in_use);
        c->part = 0u;
        br_chord_voice_audit(BR_BLOCK);
        assert(c->lend_delay == q && !c->delay_in_use);
        c->part = 255u;
        br_chord_voice_audit(BR_BLOCK);
        assert(c->lend_delay == q); /* own send does not reclaim unused ring */
        br_effective_sound[q].delay = 0u;
        br_playing = 0u; br_chord_voice_audit(BR_BLOCK); br_playing = 1u;
        assert(c->lend_delay == 255u && !(br_fx_delay_lent & (1u << q)));
    }
    {
        br_chord_voice_t *c = &br_chord_voice[BR_CHORD_DELAY_VOICE];
        assert(br_fx_delay_free(0u));
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE, 0u, 0u, &wait));
        c->part = 0u;
        br_effective_sound[3].delay = 90u;
        br_chord_voice_audit(BR_BLOCK);
        assert(c->lend_delay == 0u && c->delay_in_use);
        c->part = 255u;
        br_chord_voice_audit(BR_BLOCK);
        assert(c->lend_delay == 255u && !(br_fx_delay_lent & 1u));
        assert(!br_gd_run && !br_gd_pending && !br_gd_have[0] && !br_gd_have[1]);
        assert(!br_chord_bind_delay(BR_CHORD_DELAY_VOICE, 0u, 0u, &wait));
        assert(br_chord_bind_delay(BR_CHORD_DELAY_VOICE, 1u, 0u, &wait));
        assert(c->delay_in_use && (br_fx_delay_lent & 1u));
        br_gd_send[0][0] = 123; br_gd_send[1][0] = -456;
        br_gd_pending = br_gd_run = br_gd_have[0] = br_gd_have[1] = 1u;
        c->part = 255u; br_chord_voice_audit(BR_BLOCK);
        assert(c->lend_delay == 255u && !(br_fx_delay_lent & 1u));
        assert(!br_gd_send[0][0] && !br_gd_send[1][0] &&
               !br_gd_pending && !br_gd_run && !br_gd_have[0] && !br_gd_have[1]);
        br_effective_sound[3].delay = 0u;
    }
    assert(!br_fx_delay_lent);
    /* A stopped SAVE or JCP SILENCE can cut a ringing chord before the
     * next audit has returned its lines. Every line must be usable again. */
    br_playing = 0u;
    for (uint32_t pass = 0; pass < 3u; ++pass) {
        for (uint32_t q = 0; q < BR_PARTS; ++q) {
            uint32_t v = BR_CHORD_DELAY_VOICE + q;
            assert(br_chord_bind_delay(v, 1u, 0u, &wait));
            br_chord_voice[v].part = 0u;
            br_delay_line[q][0] = 123;
        }
        assert(br_fx_delay_lent == (1u << BR_PARTS) - 1u);
        assert(!br_engine_quiet());
        assert(es_silence_for_save());
        assert(!br_fx_delay_lent);
        for (uint32_t q = 0; q < BR_PARTS; ++q) {
            assert(br_chord_voice[BR_CHORD_DELAY_VOICE + q].lend_delay == 255u);
            assert(!br_delay_line[q][0]);
        }
    }
    puts("PASS: global delay chord loans honor shared send ownership");
    return 0;
}
