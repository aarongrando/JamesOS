/* Per-lane retrigger scheduling, a step's own sound, and actual rendered audio. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>

static void setup(void) {
    br_app_init(); fm1_ms=2000u;
    br_load_preset(BR_DRUM_PART, BR_KIT_PLAITS);
    br_part[BR_DRUM_PART].length=16u; br_part[BR_DRUM_PART].division=1u;
    for (uint32_t i=0;i<BR_STEPS;i++) {
        br_part[BR_DRUM_PART].step[i]=0;
        for (uint32_t l=0;l<BR_DRUM_LANES;l++) {
            br_seq_kit_retrig[i][l]=0; br_seq_kit_micro[i][l]=0;
            br_seq_kit_condition[i][l]=0; br_seq_kit_velocity[i][l]=100;
            br_seq_kit_length[i][l]=16;
        }
    }
    br_bpm=240u; br_playing=1;
    br_snapshot(BR_DRUM_PART); br_select_mode(BR_DRUM_PART); br_build_effective(BR_DRUM_PART);
}
static void render(void) {
    int32_t out[BR_BLOCK*2u]={0}; assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK);
}

/* One lane hits on every beat. Its fourth hit, on step 12, can have its own sound. */
#define OWN_STEP 12u
#define OWN_BLOCKS 200u   /* past the first hit of the second bar */
typedef int32_t own_audio_t[OWN_BLOCKS][BR_BLOCK*2u];
static own_audio_t own_plain, own_step, own_lane, own_stuck;

static void lane_choice(uint32_t lane, uint32_t choice) {
    br_part_t *part=&br_part[BR_DRUM_PART];
    part->revision++;
    part->sound.drum_voice_mask=br_drum_set_lane_choice(part->sound.drum_voice_mask,lane,choice);
    RING_PUBLISH(); part->revision++;
}
/* Change the lane two steps before the fourth hit and two steps after it.
 * The lane plays no new hit at either change. */
static void render_own(own_audio_t out, uint32_t lane, uint32_t packed, uint32_t base, uint32_t fourth, uint32_t after) {
    uint32_t next=(lane+1u)&3u, step;
    setup(); lane_choice(lane,base);
    step=br_step_base_duration(BR_DRUM_PART);
    for (uint32_t i=0;i<16u;i+=4u) br_part[BR_DRUM_PART].step[i]=1u<<lane;
    br_part[BR_DRUM_PART].step[OWN_STEP]|=1u<<next;        /* the next lane, with it and just after it */
    br_part[BR_DRUM_PART].step[OWN_STEP+1u]=1u<<next;
    br_seq_kit_retrig[OWN_STEP][lane]=(uint8_t)packed;
    for (uint32_t b=0;b<OWN_BLOCKS;b++) {
        if (b==(OWN_STEP-2u)*step/BR_BLOCK) lane_choice(lane,fourth);
        if (b==(OWN_STEP+2u)*step/BR_BLOCK) lane_choice(lane,after);
        memset(out[b],0,sizeof out[b]);
        assert(app_audio(out[b],BR_BLOCK)==FM1_AUDIO_RENDER_OK);
    }
}
static void check_own_sound(uint32_t lane, uint32_t base, uint32_t own) {
    uint32_t low=(base&1u) ? 2u : 0u;                      /* half the cases repeat the hit twice as well */
    uint32_t packed=low | br_drum_step_code(base,own)<<6u;
    assert(packed&BR_STEP_SOUND_MASK);
    render_own(own_plain,lane,low,base,base,base);
    render_own(own_step,lane,packed,base,base,base);
    render_own(own_lane,lane,low,base,own,base);
    render_own(own_stuck,lane,low,base,own,own);
    uint32_t step=br_step_base_duration(BR_DRUM_PART);
    uint32_t hit=OWN_STEP*step/BR_BLOCK, done=(OWN_STEP+2u)*step/BR_BLOCK;
    assert(hit>0u && hit<done && done<OWN_BLOCKS);
    /* The audio must first differ inside the fourth hit's window. */
    assert(!memcmp(own_plain,own_step,hit*sizeof own_plain[0]));
    assert(memcmp(own_plain[hit],own_step[hit],(done-hit)*sizeof own_plain[0]));
    /* The whole render, next hits and effect tails included, is the one where the lane itself plays that sound
     * for this hit alone. Leaving the lane there changes the next hit, so this would notice a sound that stuck. */
    assert(!memcmp(own_lane,own_step,sizeof own_lane));
    assert(memcmp(own_lane[done],own_stuck[done],(OWN_BLOCKS-done)*sizeof own_lane[0]));
}
int main(void) {
    setup(); br_part[BR_DRUM_PART].step[0]=3u;
    br_seq_kit_retrig[0][0]=3u; br_seq_kit_retrig[0][1]=2u | (1u<<3);
    render(); assert(br_retrig[0].count==3u && br_retrig[1].count==2u);
    uint32_t interval=br_tempo_quarter_frames()/32u;
    assert(br_retrig[0].interval==interval && br_retrig[1].interval==br_tempo_quarter_frames()/16u);
    assert(interval>BR_BLOCK);
    render(); assert(br_retrig[0].count==2u && br_retrig[1].count==2u);
    render(); assert(br_retrig[0].count==1u && br_retrig[1].count==1u);
    render(); render(); assert(br_retrig[0].count==0u);
    br_seq_kit_retrig[0][1]=0; render(); assert(br_retrig[1].count==0u);

    setup(); br_part[BR_DRUM_PART].step[0]=1u; br_seq_kit_retrig[0][0]=7u;
    br_seq_kit_condition[0][0]=BR_STEP_COND_NOT_FIRST;
    render(); assert(!br_retrig[0].count);
    setup(); br_part[BR_DRUM_PART].step[0]=1u; br_seq_kit_retrig[0][0]=7u;
    br_seq_kit_micro[0][0]=1; render(); assert(!br_retrig[0].count);
    for (uint32_t i=0;i<20 && !br_retrig[0].count;i++) render();
    assert(br_retrig[0].count); br_part[BR_DRUM_PART].step[0]=0; render();
    assert(!br_retrig[0].count);
    setup(); br_part[BR_DRUM_PART].step[0]=1u; br_seq_kit_retrig[0][0]=7u;
    render(); br_playing=0; render(); assert(!br_retrig[0].count);
    br_playing=1; br_part[BR_DRUM_PART].step[0]=0; render(); assert(!br_retrig[0].count);

    /* A later original in the same block replaces an already due repeat. */
    setup(); br_part[BR_DRUM_PART].step[0]=br_part[BR_DRUM_PART].step[1]=1u;
    br_seq_kit_retrig[0][0]=3u; br_seq_kit_retrig[1][0]=2u;
    br_seq_fire(BR_DRUM_PART,0,0,0); br_retrig[0].remaining=50u;
    br_seq_frames[BR_DRUM_PART]=1000u;
    br_micro_schedule(BR_DRUM_PART,1,0,100u,0);
    br_seq_process(BR_DRUM_PART,200u);
    assert(br_retrig[0].step==1u && br_retrig[0].count==2u && !br_retrig[0].pending);
    /* Engine reset clears runtime, preserving metadata loaded by the session. */
    br_engine_init(); assert(!br_retrig[0].count && br_seq_kit_retrig[1][0]==2u);

    /* Output must diverge only after the first scheduled repeat. */
    static int32_t baseline[6][BR_BLOCK*2u], repeated[6][BR_BLOCK*2u];
    static const uint32_t kits[]={BR_KIT_PLAITS};
    for(uint32_t i=0;i<1u;i++){
        setup(); br_load_preset(BR_DRUM_PART,kits[i]); br_part[BR_DRUM_PART].step[0]=1u;
        for (uint32_t b=0;b<6;b++) assert(app_audio(baseline[b],BR_BLOCK)==FM1_AUDIO_RENDER_OK);
        setup(); br_load_preset(BR_DRUM_PART,kits[i]); br_part[BR_DRUM_PART].step[0]=1u; br_seq_kit_retrig[0][0]=2u;
        for (uint32_t b=0;b<6;b++) assert(app_audio(repeated[b],BR_BLOCK)==FM1_AUDIO_RENDER_OK);
        assert(!memcmp(baseline[0], repeated[0], sizeof baseline[0]));
        assert(memcmp(baseline[3], repeated[3], sizeof baseline[3]));
    }

    /* All three codes from each of the lane's four sounds, on every lane. */
    for (uint32_t lane=0;lane<BR_DRUM_LANES;lane++)
        for (uint32_t base=0;base<BR_DRUM_LANE_CHOICES;base++)
            for (uint32_t own=0;own<BR_DRUM_LANE_CHOICES;own++)
                if (own!=base) check_own_sound(lane,base,own);
    puts("PASS: kit retrigger timing, lanes, cancellation and audio");
    return 0;
}
