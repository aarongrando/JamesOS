/* Session v17: kit retriggers and lane mutes have their own bytes and round-trip;
 * the settings sector reads only a complete v17 record. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "project_app_host.h"
#undef main
#include <assert.h>
#include <stdio.h>

int main(void)
{
    br_session_t saved;
    br_app_init();
    for (uint32_t step = 0; step < BR_STEPS; ++step)
        for (uint32_t lane = 0; lane < BR_DRUM_LANES; ++lane)
            br_seq_kit_retrig[step][lane] = (uint8_t)((step + lane) & 63u);
    br_kit_mute_mask = 5u;
    br_kit_solo_mask = 2u;
    br_part[BR_DRUM_PART].lane_level[0] = 0u;
    br_part[BR_DRUM_PART].lane_level[2] = 127u;
    assert(br_capture(&saved) && sizeof saved == 3584u && saved.b[4] == BR_V17_VERSION && br_session_valid(&saved));
    assert(saved.b[br_v17_wire_at(BR_V17_ROW(K, lane_mute), 0u, 0u)] == 1u && saved.b[br_v17_wire_at(BR_V17_ROW(K, lane_mute), 0u, 1u)] == 0u);
    assert(saved.b[br_v17_wire_at(BR_V17_ROW(K, lane_level), 0u, 2u)] == 127u);
    br_kit_mute_mask = 0u;
    br_kit_solo_mask = 15u;
    memset((void *)br_seq_kit_retrig, 0, sizeof br_seq_kit_retrig);
    assert(br_restore(&saved));
    assert(br_seq_kit_note[0][0] == 255u);
    assert(br_kit_mute_mask == 5u && br_kit_solo_mask == 0u);   /* solo is transient */
    assert(br_part[BR_DRUM_PART].lane_level[0] == 0u && br_part[BR_DRUM_PART].lane_level[2] == 127u);
    for (uint32_t step = 0; step < BR_STEPS; ++step)
        for (uint32_t lane = 0; lane < BR_DRUM_LANES; ++lane)
            assert(br_seq_kit_retrig[step][lane] == ((step + lane) & 63u));
    /* v23: the high bits of a retrigger byte are the step's own sound and come back as saved. */
    {
        uint32_t at = BR_V17_TOTAL_LEN - 1u;   /* kit_retrig[63][3], the last byte */
        saved.b[at] = 0xc7u;
        assert(br_session_valid(&saved) && br_restore(&saved) && br_seq_kit_retrig[63][3] == 0xc7u);
        assert(br_drum_step_choice(0u, 0xc7u) == 3u && br_drum_step_choice(3u, 0xc7u) == 2u && br_drum_step_choice(2u, 0x07u) == 2u);
        saved.b[at] = 7u; assert(br_restore(&saved));
    }
    /* v23: each lane's sound (four of them), PITCH, DECAY and TONE come back with the project, in the bits the
     * lane bytes never used; a v22 record holds none and loads neutral. */
    {
        volatile br_sound_t *kit = &br_part[BR_DRUM_PART].sound;
        br_session_t shaped;
        uint32_t voice = br_v17_wire_at(BR_V17_ROW(K, voice_choice), 0u, 0u), mute = br_v17_wire_at(BR_V17_ROW(K, lane_mute), 0u, 0u);
        for (uint32_t lane = 0; lane < BR_DRUM_LANES; ++lane) {
            kit->drum_voice_mask = br_drum_set_lane_choice(kit->drum_voice_mask, lane, 3u - lane);
            kit->drum_lane_tune = br_drum_set_lane_shape(kit->drum_lane_tune, lane, (int32_t)lane * 16 - 24);
            kit->drum_lane_decay = br_drum_set_lane_shape(kit->drum_lane_decay, lane, (int32_t)lane * 3 - 5);
            kit->drum_lane_tone = br_drum_set_lane_shape(kit->drum_lane_tone, lane, 5 - (int32_t)lane * 3);
        }
        br_kit_mute_mask = 10u;
        assert(br_capture(&shaped) && !br_v17_clamps && br_session_valid(&shaped));
        assert(shaped.b[voice] == br_v23_voice_byte(3u, -24) && shaped.b[voice + 3u] == br_v23_voice_byte(0u, 24));
        assert(shaped.b[mute + 1u] == br_v23_mute_byte(1u, -2, 2) && shaped.b[mute + 3u] == br_v23_mute_byte(1u, 4, -4));
        kit->drum_voice_mask = 0u; kit->drum_lane_tune = kit->drum_lane_decay = kit->drum_lane_tone = 0u; br_kit_mute_mask = 0u;
        assert(br_restore(&shaped) && !br_v17_clamps && br_kit_mute_mask == 10u);
        for (uint32_t lane = 0; lane < BR_DRUM_LANES; ++lane) {
            assert(br_drum_lane_choice(kit->drum_voice_mask, lane) == 3u - lane);
            assert(br_drum_voice_id(kit->drum_voice_mask, lane) == (lane == 3u ? 6u : lane == 2u ? 5u : lane == 1u ? 9u : 12u));
            assert(br_drum_lane_shape(kit->drum_lane_tune, lane) == (int32_t)lane * 16 - 24);
            assert(br_drum_lane_shape(kit->drum_lane_decay, lane) == (int32_t)lane * 3 - 5);
            assert(br_drum_lane_shape(kit->drum_lane_tone, lane) == 5 - (int32_t)lane * 3);
        }
        /* The kit never reads the synth tracks' glide and gate words it borrows, and they never reach a synth track. */
        assert(!br_part[BR_DRUM_PART].sound.amp_mode && !br_part[0].sound.portamento && !br_part[0].sound.lpg_gate);
        /* out-of-range shaping: the sound and mute stay, the shaping goes, counted */
        shaped.b[voice] = (uint8_t)(1u | (25u << 2u)); shaped.b[mute] = (uint8_t)(1u | (125u << 1u));
        assert(br_restore(&shaped) && br_v17_clamps == 2u && br_drum_lane_choice(kit->drum_voice_mask, 0u) == 1u &&
               !br_drum_lane_shape(kit->drum_lane_tune, 0u) && (br_kit_mute_mask & 1u) &&
               !br_drum_lane_shape(kit->drum_lane_decay, 0u) && !br_drum_lane_shape(kit->drum_lane_tone, 0u));
        /* as a v22 record: neutral shaping; a sound above 2 clamps as it did */
        kit->drum_lane_tune = kit->drum_lane_decay = kit->drum_lane_tone = 0u;
        assert(br_capture(&shaped)); shaped.b[4] = BR_V22_VERSION; shaped.b[voice + 2u] = 3u;
        kit->drum_lane_tune = 0x01010101u;
        assert(br_restore(&shaped) && br_v17_clamps == 1u && br_drum_lane_choice(kit->drum_voice_mask, 2u) == 2u);
        assert(!kit->drum_lane_tune && !kit->drum_lane_decay && !kit->drum_lane_tone);
        br_kit_mute_mask = 5u;
    }
    /* The settings sector: a complete v17 record loads; anything shorter is kept and protected. */
    br_seq_kit_retrig[0][0] = 63u;
    assert(br_capture(&saved));
    assert(!settings_save(&saved, sizeof saved));
    br_seq_kit_retrig[0][0] = 0u;
    br_load_session();
    assert(!br_session_save_blocked() && br_seq_kit_retrig[0][0] == 63u);
    assert(!settings_save(&saved, sizeof saved - 1u));
    br_load_session();
    assert(br_session_save_blocked());
    puts("session retrigger persistence passed");
    return 0;
}
