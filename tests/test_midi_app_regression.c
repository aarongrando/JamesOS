/* Real-app MIDI routing/recording regressions. No hardware. */
#define DINGHY_HOST 1
#define MIDI_OUT_TEST_CAPTURE 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <stdio.h>
#include <string.h>
static int failed;
#define CHECK(c, name) do { if (!(c)) { fprintf(stderr, "FAIL: %s\n", name); ++failed; } } while (0)
static void setup(void)
{
    br_app_init();
    memset(&br_midi_routes, 0, sizeof br_midi_routes);
    br_ui_recording_state_reset();
    for (unsigned i=0;i<7;++i) br_midi_channels[i]=(uint8_t)(i+1);
    br_recording=1; br_playing=0; br_ui.cursor=0;
}
/* platform.c supplies silence on every call. The mixer adds to that
 * buffer, so reusing a previous block feeds the master output back in. */
static uint32_t render_block(int32_t *audio)
{
    memset(audio, 0, 2u * BR_BLOCK * sizeof *audio);
    return app_audio(audio, BR_BLOCK);
}
/* Panic releases are paced through the same foreground loop as ordinary offs. */
static void channel_mode(uint8_t status, uint8_t cc)
{
    mq[mq_w % 64u][0] = status; mq[mq_w % 64u][1] = cc; mq[mq_w % 64u][2] = 0;
    ++mq_w;
    int32_t audio[BR_BLOCK * 2] = {0};
    for (unsigned i = 0; i < 16; ++i) {
        br_app_tick();
        if (mq_w == mq_r && !br_midi_routes.release_cursor) return;
        CHECK(render_block(audio) == FM1_AUDIO_RENDER_OK, "render during paced release");
    }
    CHECK(0, "channel mode releases drained");
}
int main(void)
{
    setup();
    br_midi(0x90,60,100); br_midi(0x90,60,100);
    CHECK((*br_record_hold_for(0, 60)).active, "synth retrigger is held");
    /* The second strike ended the first (its voice and its recorded note); the next note-off ends the
     * second, so a note-off that never comes cannot leave the key stuck. The other note-off finds nothing. */
    br_midi(0x80,60,0);
    CHECK(!(*br_record_hold_for(0, 60)).active, "synth first off closes the newest hit");
    br_midi(0x80,60,0);
    CHECK(!(*br_record_hold_for(0, 60)).active && !br_midi_route_held(&br_midi_routes,1,60), "synth second off finds nothing");
    setup();
    br_midi(0x93,36,100); br_midi(0x93,52,100);
    CHECK((*br_record_hold_for(3, br_drum_lane_note(0))).active, "kit retrigger is held");
    br_midi(0x83,36,0);
    CHECK((*br_record_hold_for(3, br_drum_lane_note(0))).active, "kit stale pitch off preserves newest hit");
    br_midi(0x83,52,0);
    CHECK(!(*br_record_hold_for(3, br_drum_lane_note(0))).active, "kit final pitch off closes recording");
    setup();
    br_midi(0x90,60,100);
    br_midi_channel_set(0,2); br_midi_channel_set(0,1);
    br_midi(0x90,60,100);
    br_midi(0x80,60,0);
    CHECK((*br_record_hold_for(0, 60)).active, "reassigned stale off preserves new hit");
    br_midi(0x80,60,0);
    CHECK(!(*br_record_hold_for(0, 60)).active, "reassigned final off closes recording");
    setup();
    br_midi_channel_set(4,4); /* D1 and D2 share channel 4 */
    br_midi(0x93,33,100);
    CHECK((*br_record_hold_for(3, br_drum_lane_note(0))).active && (*br_record_hold_for(3, br_drum_lane_note(1))).active, "duplicate channel records both lanes");
    br_midi(0x83,33,0);
    CHECK(!(*br_record_hold_for(3, br_drum_lane_note(0))).active && !(*br_record_hold_for(3, br_drum_lane_note(1))).active, "duplicate channel releases both lane records");
    setup();
    for (unsigned lane = 0; lane < BR_DRUM_LANES; ++lane) {
      uint32_t note = br_drum_lane_note(lane);
      CHECK(br_record_note_begin(BR_DRUM_PART, note, 100, 1, lane, 1), "each kit lane records independently");
      CHECK(br_record_hold_for(BR_DRUM_PART, note)->active, "kit lane hold is active");
    }
    CHECK(br_record_hold_for(BR_DRUM_PART, 35) == br_record_hold_for(BR_DRUM_PART, 36),
          "MIDI aliases share the same kit lane hold");
    br_record_note_cancel_part(BR_DRUM_PART, 0);
    for (unsigned lane = 0; lane < BR_DRUM_LANES; ++lane) {
      br_record_hold_t *hold = br_record_hold_for(BR_DRUM_PART, br_drum_lane_note(lane));
      CHECK(!hold->active && hold->midi_stale_offs == 1, "cancel clears each kit lane once");
    }
    br_ui_recording_state_reset();
    for (unsigned lane = 0; lane < BR_DRUM_LANES; ++lane)
      CHECK(!br_record_kit_hold[lane].midi_stale_offs, "reset clears each kit lane");
    setup();
    { br_session_t saved; CHECK(br_capture(&saved), "capture before recall");
      br_midi(0x90,60,100); CHECK(br_restore(&saved), "restore while MIDI held");
      br_midi(0x90,60,100); br_midi(0x80,60,0);
      CHECK((*br_record_hold_for(0, 60)).active, "pre-recall off preserves new hit");
      br_midi(0x80,60,0);
      CHECK(!(*br_record_hold_for(0, 60)).active, "post-recall final off closes record"); }
    setup();
    { uint16_t physical;
      br_midi(0x90,60,100);
      physical=br_record_note_begin(0,60,100,0,0,0);
      br_midi(0x80,60,0);
      CHECK((*br_record_hold_for(0, 60)).active && (*br_record_hold_for(0, 60)).generation == physical, "MIDI off preserves replacement physical recording");
      br_record_note_finish(0,60,physical);
      CHECK(!(*br_record_hold_for(0, 60)).active, "physical off finishes own recording"); }
    setup();
    { uint16_t physical=br_record_note_begin(0,60,100,0,0,0);
      br_midi(0x90,60,100);
      br_record_note_finish(0,60,physical);
      CHECK((*br_record_hold_for(0, 60)).active && (*br_record_hold_for(0, 60)).midi_source, "old physical off preserves replacement MIDI recording");
      br_midi(0x80,60,0);
      CHECK(!(*br_record_hold_for(0, 60)).active, "MIDI off finishes own recording"); }
    /* HOLD replaces a gesture on every listening track. No previous member of the same
     * fan-out may make a later destination appear to have a finger still down. */
    setup(); br_arp_on = br_hold_on = 1u;
    br_midi_channel_set(1, 1);
    br_midi(0x90, 53, 100); br_midi(0x80, 53, 0); br_midi(0x90, 55, 100);
    for (unsigned p = 0; p < 2; ++p)
        CHECK(br_arp_keys[p].count == 1u && br_arp_keys[p].notes[0] == 55u,
              "a new gesture replaces both tracks' latched sets");
    br_midi(0x90, 60, 100);
    for (unsigned p = 0; p < 2; ++p)
        CHECK(br_arp_keys[p].count == 2u, "a second held note extends both sets");
    br_midi(0x80, 55, 0); br_midi(0x90, 60, 0);
    for (unsigned ci = 0; ci < 2; ++ci) {
        channel_mode(0xB0, ci ? 120 : 123);
        for (unsigned p = 0; p < 2; ++p)
            CHECK(br_arp_keys[p].count == 2u, "channel panic leaves latched notes alone");
    }
    br_hold_toggle();
    CHECK(!br_arp_keys[0].count && !br_arp_keys[1].count, "unlatch clears released notes");
    br_arp_on = 0u;

    for (unsigned ci = 0; ci < 2; ++ci) {
        const unsigned cc = ci ? 120u : 123u;
        setup(); br_arp_on = 1u;
        br_key_down(0u, 1);
        unsigned key = br_ui.held_note[0] - 1u;
        CHECK(key < 128u && br_arp_keys[0].count == 1u, "local key enters ARP");
        br_midi(0x90, key, 100); br_midi(0x90, key + 1u, 100);
        channel_mode(0xb0, cc);
        CHECK(br_arp_keys[0].count == 1u && br_arp_keys[0].notes[0] == key,
              "channel panic leaves the local ARP key alone");
        br_key_up(0u);
        CHECK(!br_arp_keys[0].count, "last owner releases local ARP key");
        br_arp_on = 0u;

        setup(); br_mpe_set(1u);
        br_midi(0x91, 60, 100); br_midi(0x92, 67, 100);
        channel_mode(0xb1, cc);    /* member channel */
        CHECK(!br_midi_route_find(&br_midi_routes, 2, 60) &&
              br_midi_route_held(&br_midi_routes, 3, 67) == 1u, "MPE member panic keeps the other member");
        CHECK(!br_record_hold_for(0, 60)->active && br_record_hold_for(0, 67)->active,
              "MPE member panic leaves other recording open");
        br_midi(0x91, 60, 100);
        channel_mode(0xb0, cc);    /* master channel */
        CHECK(!br_midi_route_find(&br_midi_routes, 2, 60) &&
              !br_midi_route_find(&br_midi_routes, 3, 67), "MPE master frees all zone members");
        br_midi(0x92, 67, 100); br_midi(0x82, 67, 0);
        CHECK(!br_record_hold_for(0, 67)->active, "re-strike after MPE panic ends on first off");
        br_mpe_set(0u);
    }
    setup(); br_mpe_set(1u);
    br_midi(0x91, 60, 100); br_midi(0x92, 60, 105);
    br_midi(0x81, 60, 0);
    CHECK(br_record_hold_for(0,60)->active && br_record_hold_for(0,60)->midi_source == 3u,
          "one MPE member's off leaves another member's same-pitch recording open");
    br_midi(0x82, 60, 0);
    CHECK(!br_record_hold_for(0,60)->active, "the correct member ends the replacement recording");
    br_mpe_set(0u);
    /* The same controller can target synths and selected kit lanes. */
    setup(); br_midi_channel_set(3,1); br_midi_channel_set(5,1);
    uint8_t lane = br_part[3].lane_level[1], other = br_part[1].sound.timbre;
    br_midi(0xb0, 7, 23);
    CHECK(br_part[0].sound.level == 23 && br_part[3].lane_level[0] == 23 &&
          br_part[3].lane_level[2] == 23 && br_part[3].lane_level[1] == lane, "CC7 addresses matching kit lanes only");
    br_midi(0xb0, 71, 44); br_midi(0xb0, 74, 45); br_midi(0xb0, 75, 46);
    br_midi(0xb0, 76, 127); br_midi(0xb0, 77, 48);
    for (unsigned p=0; p<=3; p+=3)
        CHECK(br_part[p].sound.timbre == 45 && br_part[p].sound.color == 44 &&
              br_part[p].sound.plaits_harmonics == 46 && br_part[p].sound.filter == 48,
              "HOME and filter CCs reach both synth and kit");
    CHECK(br_part[0].sound.plaits_aux == 127 && br_part[3].sound.gate == BR_GATE_OPEN &&
          br_part[1].sound.timbre == other, "CC76 sets OSC MIX and kit gate on the matching tracks");
    br_midi(0xb0, 76, 51); CHECK(br_part[3].sound.gate == 51, "kit gate below OPEN");
    uint32_t rev = br_part[0].revision;
    br_midi(0xb0, 72, 17); br_midi(0xb0, 95, 127);
    CHECK(br_part[0].revision == rev, "unassigned CCs do not publish changes");
    /* Full ledger must recover after either channel panic, with no per-note offs. */
    for (unsigned ccidx=0;ccidx<2;++ccidx) {
      uint8_t cc = ccidx ? 120u : 123u;
      int32_t audio[BR_BLOCK*2];
      setup();
      for (unsigned cycle=0;cycle<4;++cycle) {
        for (unsigned note=0;note<64;++note) {
          br_midi(0x90,(uint8_t)note,100);
          if ((note & 7u)==7u) CHECK(render_block(audio)==FM1_AUDIO_RENDER_OK, "render during fill");
        }
        unsigned used=0;
        for (unsigned i=0;i<BR_MIDI_ROUTE_NOTES;++i) used += br_midi_routes.note[i].channel != 0;
        CHECK(used==64u, "64 input notes fill route ledger");
        channel_mode(0xb0, cc);
        CHECK(render_block(audio)==FM1_AUDIO_RENDER_OK, "render after channel panic");
        used=0;
        for (unsigned i=0;i<BR_MIDI_ROUTE_NOTES;++i) used += br_midi_routes.note[i].channel != 0;
        CHECK(used==0u, "channel panic clears note ownership");
        br_midi(0x90,100,100);
        CHECK((*br_record_hold_for(0, 100)).active, "new note after panic is routed and recorded");
        CHECK(render_block(audio)==FM1_AUDIO_RENDER_OK, "render new note");
        CHECK(br_env[0].note == 100u && br_env[0].stage != BR_ENV_OFF, "new note after panic reaches synth engine");
        br_midi(0x80,100,0);
        CHECK(!(*br_record_hold_for(0, 100)).active, "new note off closes recording");
        CHECK(render_block(audio)==FM1_AUDIO_RENDER_OK, "render new note off");
      }
    }
#if BR_PRODUCT_SMK37
    setup();
    br_midi_channel_set(BR_SYNTH_PARTS+1u, 16u);
    br_smk_midi_pad(1u, 111u);
    CHECK(host_midi_out_last_status==0x9fu && host_midi_out_last_note==br_drum_lane_note(1u), "pad lane channel");
    uint32_t sent = host_midi_out_count;
    br_smk_midi_pad(1u, 100u);
    CHECK(host_midi_out_count==sent+2u, "retrigger retires previous pad hit");
    br_midi_channel_set(BR_SYNTH_PARTS+1u, 0u);
    CHECK(host_midi_out_last_status==0x8fu && host_midi_out_count==sent+3u, "pad off goes to original channel");
    br_smk_midi_pad(1u, 0u); br_smk_midi_pad(1u, 100u);
    CHECK(host_midi_out_count==sent+3u, "muted pad output");
    br_midi_channel_set(0u, 10u);
    br_smk_midi_expression(0u, 8192u, 63u, 127u);
    CHECK(host_midi_out_last_status==0xb9u && host_midi_out_last_note==64u, "pedal follows track channel");
    br_smk_midi_expression(0u, 8000u, 63u, 127u);
    CHECK(host_midi_out_last_status==0xe9u, "bend follows track channel");
    br_smk_midi_expression(0u, 8000u, 64u, 127u);
    CHECK(host_midi_out_last_status==0xb9u && host_midi_out_last_note==1u, "mod follows track channel");
    sent = host_midi_out_count;
    br_midi_channel_set(0u, 0u);
    br_smk_midi_expression(0u, 8000u, 64u, 127u);
    CHECK(host_midi_out_count==sent+3u && host_midi_out_last_status==0xb9u, "expression released on old channel");
    br_smk_midi_expression(0u, 9000u, 0u, 0u);
    CHECK(host_midi_out_count==sent+3u, "muted expression output");
#endif
    if (!failed) puts("MIDI actual-app regressions passed");
    return failed ? 1 : 0;
}
