/* Host-only end-to-end prototype through the real audio MIDI/clock APIs. */
#define BR_MIDI_CLOCK 1
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
#include <stdio.h>
static void clock_event(uint8_t status, uint32_t tick)
{ br_engine_clock_midi_event(status, tick, br_midi_clock_generation); }
static uint64_t frame;
static uint32_t half, lead_frames, timer_origin;
static void setup_at(uint32_t lead, uint32_t origin)
{
    br_app_init(); br_load_preset(0u, BR_FIRST_PLAITS);
    br_part[0].length=3u; br_part[0].division=1u; br_swing=77u;
    for (uint32_t i=0u;i<3u;++i) {
        br_part[0].step[i]=BR_NOTE_STEP(60u+i,100u);
        br_seq_synth_velocity[0][i]=255u; br_seq_synth_length[0][i]=16u;
        br_seq_synth_micro[0][i]=0;
    }
    if (!br_arp_on) br_arp_toggle();
    br_part[0].arp_rate=2u; br_arp_add(0u,60u,0u);
    memset(&br_clock_experiment,0,sizeof br_clock_experiment);
    br_midi_clock_enabled=1u; frame=0u; half=0u; lead_frames=lead; timer_origin=origin;
    br_engine_clock_dma_edge(origin,0u,lead);
}
static void setup(void) { setup_at(BR_BLOCK,0u); }
/* edge_late: the next edge's interrupt is entered this many ticks late (interrupts held off);
 * skip_edge: that many edges go by unobserved before the next one is reported: what an overrunning half
 * does on this hardware (one pending flag, cleared after the render), and what a dropped late block does. */
static int32_t edge_late; static unsigned skip_edge;
static void block(void)
{
    int32_t out[BR_BLOCK*2u]={0};
    assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK);
    frame+=BR_BLOCK; half^=1u;
    while (skip_edge) { --skip_edge; frame+=BR_BLOCK; half^=1u; }
    uint32_t observed=timer_origin+(uint32_t)((frame*24000000u)/FS);
    observed = half ? observed + 100u : observed - 100u;
    observed += (uint32_t)edge_late; edge_late=0;
    br_engine_clock_dma_edge(observed,half,lead_frames);
}
/* Pulses a host delivered together: the same receipt time for each. */
static uint32_t ticks_now(void) { return (uint32_t)((frame*24000000u)/FS); }
/* The follower's phase in pulses at the last pulse it took, to the nearest quarter pulse. */
static int32_t follower_quarters(void)
{ return (int32_t)((br_clock_experiment.follower.phase_q16 + 8192u) >> 14); }
/* A steady 120 BPM clock for `blocks` blocks, START at block 20; next_tick carries on. */
static void steady(uint32_t blocks, uint32_t *next_tick, uint32_t *sent_after_start)
{
    unsigned started = *sent_after_start != UINT32_MAX;
    for (uint32_t b=0u;b<blocks;++b) {
        uint32_t now=ticks_now();
        if (!started && b==20u) { clock_event(0xfau,now); started=1u; *sent_after_start=0u; }
        while (*next_tick <= now) {
            clock_event(0xf8u,*next_tick); *next_tick += 500000u;
            if (started) ++*sent_after_start;
        }
        block(); assert(!br_clock_experiment.invalid);
    }
}
int main(void)
{
    /* Once a lost clock is idle for more than the projection limit, it must
     * remain quiet rather than report an invalid event on every audio block. */
    setup();
    br_clock_experiment.follower.have_tick=0u;
    br_clock_experiment.follower.pending=0u;
    br_clock_experiment.follower.running=0u;
    br_clock_experiment.follower.now=100u;
    br_clock_experiment.render_frame=100u+0x01000000u;
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    uint32_t idle_invalid_before=br_clock_fail_count[0];
#endif
    br_clock_project(); br_clock_project();
    assert(!br_clock_experiment.invalid);
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    assert(br_clock_fail_count[0]==idle_invalid_before);
#endif
    br_clock_experiment.follower.pending=0xfau;
    br_clock_project();
    assert(br_clock_experiment.invalid);
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    assert(br_clock_fail_count[0]==idle_invalid_before+1u);
#endif
    setup();
    uint32_t next_tick=0u; uint64_t last_phase=0u; unsigned saw_start=0u;
    for (uint32_t b=0u;b<1800u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick <= now) {
            clock_event(0xf8u,next_tick);
            next_tick += b < 1000u ? 500000u : 600000u;
        }
        if (b==20u) clock_event(0xfau,now);
        block();
        assert(!br_clock_experiment.invalid);
        if (br_playing) {
            if (!saw_start) assert(br_arp_state[0].step_count == 1u);
            saw_start=1u;
            assert(br_clock_experiment.phase_q16 >= last_phase);
            last_phase=br_clock_experiment.phase_q16;
        }
    }
    assert(saw_start && br_arp_state[0].step_count > 30u);
    /* A clock gap triggers stop/wait rather than internal tempo fallback. */
    for (uint32_t b=0u;b<30u;++b) block();
    assert(!br_playing && br_clock_experiment.invalid);
    uint32_t stopped_arp_steps=br_arp_state[0].step_count;
    for (uint32_t b=0u;b<100u;++b) block();
    assert(br_arp_state[0].step_count == stopped_arp_steps && !br_arp_state[0].sounding);
    /* New pulses relock while stopped; Continue waits for a new clock. */
    uint32_t resume_tick=(uint32_t)((frame*24000000u)/FS)+100000u;
    for (uint32_t b=0u;b<300u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (resume_tick<=now) { clock_event(0xf8u,resume_tick); resume_tick+=600000u; }
        block();
    }
    assert(!br_playing && br_midi_clock_active);
    clock_event(0xfbu,(uint32_t)((frame*24000000u)/FS));
    block(); assert(!br_playing);
    for (uint32_t b=0u;b<20u && !br_playing;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (resume_tick<=now) { clock_event(0xf8u,resume_tick); resume_tick+=600000u; }
        block();
    }
    assert(br_playing && !br_clock_experiment.invalid);
    /* Local Stop shares MIDI pause semantics and freezes follower phase. */
    br_buttons(1u << BTN_PLAY); block();
    assert(!br_playing && br_midi_paused && !br_clock_experiment.follower.running);
    uint64_t frozen = br_clock_experiment.follower.phase_q16;
    block(); assert(br_clock_experiment.follower.phase_q16 == frozen);
    clock_event(0xfbu,(uint32_t)((frame*24000000u)/FS)); block();
    for (uint32_t b=0u;b<20u && !br_playing;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (resume_tick<=now) { clock_event(0xf8u,resume_tick); resume_tick+=600000u; }
        block();
    }
    assert(br_playing && !br_clock_experiment.invalid);
    /* Changing clock source must not leave the experimental phase frozen. */
    br_midi_clock_enabled=0u; block();
    assert(!br_playing && !br_clock_experiment.enabled);
    /* An isolated pulse authorises the first step while the follower
     * verifies tempo. Check six-clock sixteenths against the DMA horizon.
     * Run past acquisition and the first bar, even at a different local BPM. */
    const uint32_t pulse_ticks[] = {2000000u, 1000000u, 500000u, 200000u};
    for (uint32_t j=0u;j<4u;++j) {
        setup(); br_swing=0u; br_part[0].length=16u;
        clock_event(0xfau,0u); block();
        assert(!br_playing);
        uint32_t nt=ticks_now(), origin=nt, seen=0u, steps=0u;
        for (uint32_t b=0u;b<1700u && seen<109u;++b) {
            while (nt<=ticks_now()) { clock_event(0xf8u,nt); nt+=pulse_ticks[j]; ++seen; }
            block();
            assert(!br_clock_experiment.invalid);
            if (b==1u) {
                assert(br_playing && !br_midi_clock_active && seen==1u);
                assert(br_arp_state[0].step_count==1u && br_step_pos[0]==0u);
            }
            if (b) assert(br_playing);
            assert(!!br_midi_clock_active == (seen>=49u));
            if (br_clock_experiment.track[0].ordinal!=steps) {
                ++steps;
                assert(br_clock_experiment.track[0].ordinal==steps);
                assert(br_step_pos[0]==(steps-1u)%16u);
                /* After the first hit, the sound belongs in the writable
                 * DMA half containing the target time. Allow two audio
                 * frames either way for timestamp quantisation. */
                uint64_t at=origin+(uint64_t)(steps-1u)*6u*pulse_ticks[j];
                uint64_t end=(frame+lead_frames)*24000000u/FS;
                if (steps>1u) assert(at+1200u >= end-BR_BLOCK*24000000ull/FS && at<=end+1200u);
            }
        }
        assert(steps>=18u && !br_clock_experiment.pulse_tracks);
    }
    /* 47 warm pulses at 300 BPM. The first pulse after Start is less
     * than 1.5 ms old at block entry. The next (1.62 ms early) completes
     * the second acquisition window before the downbeat can be rendered. */
    {
        uint32_t nt=2414204u;
        setup(); br_part[0].arp_rate=4u;
        for (uint32_t i=0u;i<49u;++i) {
            while (ticks_now()<nt) block();
            if (i==47u) clock_event(0xfau,nt-24000u);
            clock_event(0xf8u,nt); block();
            if (i==47u) assert(!br_midi_clock_active && br_clock_experiment.wait_transport);
            nt+=i==47u ? 161053u : 200000u;
        }
        assert(br_playing && br_midi_clock_active && !br_clock_experiment.invalid);
        assert(br_arp_state[0].step_count==1u && br_clock_experiment.arp_start_phase_q16==0u);
        assert(br_step_pos[0]==0u && br_clock_experiment.track[0].ordinal==1u);
    }
    /* A single pulse never generates a second step on internal tempo. */
    setup(); br_swing=0u; br_part[0].division=2u; clock_event(0xfau,0u); clock_event(0xf8u,0u);
    block(); block(); assert(br_playing);
    for (uint32_t i=0u; i<80u; ++i) {
        block(); assert(br_clock_experiment.track[0].ordinal==1u);
    }
    assert(!br_playing && br_clock_experiment.invalid);
    /* Stop before lock, keep receiving clocks, then resume the paused
     * step. A rewind instead of a bare Continue resets its phase. */
    for (uint32_t rewind=0u; rewind<=1u; ++rewind) {
        uint32_t nt=0u, sent=0u;
        setup(); br_swing=0u;
        clock_event(0xfau,0u);
        steady(32u,&nt,&sent);
        assert(br_playing && br_step_pos[0]==1u && !br_midi_clock_active);
        uint64_t phase=br_clock_experiment.phase_end_q16;
        uint32_t left=br_seq_frames[0];
        clock_event(0xfcu,ticks_now()); steady(10u,&nt,&sent);
        assert(!br_playing && br_midi_paused && br_seq_frames[0]==left);
        assert(br_clock_experiment.follower.phase_q16==phase);
        while (nt<=ticks_now()) steady(1u,&nt,&sent);
        if (rewind) clock_event(BR_CLOCK_SPP_ZERO,ticks_now());
        clock_event(0xfbu,ticks_now());
        steady(5u,&nt,&sent);
        assert(br_playing && br_step_pos[0]==(rewind ? 0u : 1u));
        steady(230u,&nt,&sent);
        assert(br_playing && br_midi_clock_active && !br_clock_experiment.pulse_tracks);
    }
    /* Two clocks a host delivered together (one USB packet: one receipt time)
     * are two pulses. Before lock both are counted and the sync stays valid. */
    setup(); clock_event(0xfau,0u);
    clock_event(0xf8u,0u); clock_event(0xf8u,0u);
    block();
    assert(!br_playing && !br_clock_experiment.invalid &&
           br_clock_experiment.wait_transport == 0xfau &&
           br_clock_experiment.follower.acquisition_raw_intervals == 1u);
    /* Locked and playing: one pulse held back and delivered with the next
     * neither stops the transport nor moves the phase or the tempo. */
    {
        uint32_t nt=0u, sent=UINT32_MAX;
        setup(); steady(400u,&nt,&sent);
        assert(br_playing && br_clock_experiment.follower.locked);
        nt += 500000u;                                  /* this pulse waits for the next one */
        while (ticks_now() < nt) { block(); assert(!br_clock_experiment.invalid && br_playing); }
        clock_event(0xf8u,nt); clock_event(0xf8u,nt); sent += 2u; nt += 500000u;
        block(); assert(!br_clock_experiment.invalid && br_playing);
        assert(!br_clock_experiment.suspect_pause && br_clock_experiment.follower.locked);
        steady(400u,&nt,&sent);
        assert(br_playing && br_clock_experiment.follower.locked);
        assert(br_midi_clock_bpm>=119u && br_midi_clock_bpm<=121u);
        if (follower_quarters() < 4*(int32_t)(sent-1u)-1 || follower_quarters() > 4*(int32_t)(sent-1u)+1) {
            fprintf(stderr,"one pair: phase %d quarter pulses, sent %u\n",follower_quarters(),sent);
            assert(0);
        }
    }
    /* Three pulses delivered together after a hole of three periods. */
    {
        uint32_t nt=0u, sent=UINT32_MAX;
        setup(); steady(400u,&nt,&sent);
        nt += 1000000u;
        while (ticks_now() < nt) { block(); assert(!br_clock_experiment.invalid && br_playing); }
        clock_event(0xf8u,nt); clock_event(0xf8u,nt); clock_event(0xf8u,nt); sent += 3u; nt += 500000u;
        steady(400u,&nt,&sent);
        assert(br_playing && br_clock_experiment.follower.locked && !br_clock_experiment.suspect_pause);
        assert(br_midi_clock_bpm>=119u && br_midi_clock_bpm<=121u);
        if (follower_quarters() < 4*(int32_t)(sent-1u)-1 || follower_quarters() > 4*(int32_t)(sent-1u)+1) {
            fprintf(stderr,"three together: phase %d quarter pulses, sent %u\n",follower_quarters(),sent);
            assert(0);
        }
    }
    /* A host that always delivers pulses two at a time: the tempo is still
     * the source's, nothing is taken for a slower clock, and it keeps playing. */
    {
        uint32_t nt=0u, sent=UINT32_MAX;
        setup(); steady(400u,&nt,&sent);
        for (uint32_t b=0u;b<1500u;++b) {
            uint32_t now=ticks_now();
            while (nt + 500000u <= now) {               /* the pair goes out at its second pulse's time */
                clock_event(0xf8u,nt+500000u); clock_event(0xf8u,nt+500000u);
                nt += 1000000u; sent += 2u;
            }
            block();
            assert(!br_clock_experiment.invalid && br_playing && !br_clock_experiment.suspect_pause);
        }
        assert(br_clock_experiment.follower.locked);
        assert(br_midi_clock_bpm>=119u && br_midi_clock_bpm<=121u);
        if (follower_quarters() < 4*(int32_t)(sent-1u)-1 || follower_quarters() > 4*(int32_t)(sent-1u)+1) {
            fprintf(stderr,"pairs: phase %d quarter pulses, sent %u\n",follower_quarters(),sent);
            assert(0);
        }
    }
    /* The same host from a cold START, no clock before it: pairs from the first
     * pulse are what a 60 BPM clock sent twice in one packet gives. The follower
     * refuses them before it locks; the transport plays at neither tempo, the
     * wait for lock ends, and the stop word says INVALID. */
    {
        uint32_t nt=0u, sent=0u, stop_before=br_engine_clock_stop_word();
        setup(); clock_event(0xfau,0u);
        for (uint32_t b=0u;b<1500u && !br_clock_experiment.invalid;++b) {
            uint32_t now=ticks_now();
            while (nt + 500000u <= now) {
                clock_event(0xf8u,nt+500000u); clock_event(0xf8u,nt+500000u);
                nt += 1000000u; sent += 2u;
            }
            block(); assert(!br_playing && !br_clock_experiment.follower.locked);
        }
        assert(br_clock_experiment.invalid && !br_playing && !br_clock_experiment.wait_transport && sent <= 48u);
        assert((br_engine_clock_stop_word()&15u)==((stop_before&15u)<15u ? (stop_before&15u)+1u : 15u) &&
               ((br_engine_clock_stop_word()>>24)&31u)==BR_CLOCK_FAIL_INVALID);
    }
    /* A host that holds pulses back two at a time and then sends one alone, by
     * turns, from a cold START: not a clock sent twice. The follower locks on
     * the source's tempo and counts every pulse. */
    {
        uint32_t nt=0u, sent=0u;
        setup(); clock_event(0xfau,0u);
        for (uint32_t b=0u;b<1500u;++b) {
            uint32_t now=ticks_now();
            while (nt + 1000000u <= now) {
                clock_event(0xf8u,nt+500000u); clock_event(0xf8u,nt+500000u);
                clock_event(0xf8u,nt+1000000u);
                nt += 1500000u; sent += 3u;
            }
            block(); assert(!br_clock_experiment.invalid);
        }
        assert(br_playing && br_clock_experiment.follower.locked);
        assert(br_midi_clock_bpm>=119u && br_midi_clock_bpm<=121u);
        if (follower_quarters() < 4*(int32_t)(sent-1u)-1 || follower_quarters() > 4*(int32_t)(sent-1u)+1) {
            fprintf(stderr,"pairs and singles from START: phase %d quarter pulses, sent %u\n",follower_quarters(),sent);
            assert(0);
        }
    }
    /* START while locked, its first two pulses delivered together: the
     * second is one pulse into the bar, not the downbeat again. */
    {
        uint32_t nt=0u, sent=0u;
        setup();
        for (uint32_t b=0u;b<400u;++b) {
            uint32_t now=ticks_now();
            while (nt <= now) { clock_event(0xf8u,nt); nt += 500000u; }
            block(); assert(!br_clock_experiment.invalid);
        }
        assert(br_clock_experiment.follower.locked && !br_playing);
        nt += 500000u;
        while (ticks_now() < nt) block();
        clock_event(0xfau,nt); clock_event(0xf8u,nt); clock_event(0xf8u,nt); sent = 2u; nt += 500000u;
        block(); assert(!br_clock_experiment.invalid && br_playing);
        for (uint32_t b=0u;b<400u;++b) {
            uint32_t now=ticks_now();
            while (nt <= now) { clock_event(0xf8u,nt); nt += 500000u; ++sent; }
            block(); assert(!br_clock_experiment.invalid && br_playing);
        }
        if (follower_quarters() < 4*(int32_t)(sent-1u)-1 || follower_quarters() > 4*(int32_t)(sent-1u)+1) {
            fprintf(stderr,"START with a pair: phase %d quarter pulses, sent %u\n",follower_quarters(),sent);
            assert(0);
        }
    }
    /* A pulse stamped before the one already taken is still refused. */
    {
        uint32_t nt=0u, sent=UINT32_MAX;
        setup(); steady(400u,&nt,&sent);
        assert(br_playing);
        uint32_t now=ticks_now();
        clock_event(0xf8u,now); clock_event(0xf8u,now-1000u);
        block(); assert(!br_playing && br_clock_experiment.invalid);
    }
    /* A full shared event queue invalidates sync, clears a pending Start,
     * and leaves no clock transport running. */
    setup();
    for (uint32_t i=0u;i<BR_EVENT_CAP;++i) clock_event(0xfau,0u);
    clock_event(0xfcu,0u); block();
    assert(!br_playing && br_clock_experiment.invalid &&
           !br_clock_experiment.follower.running && !br_clock_experiment.follower.pending);
    /* A sudden 2x tempo change suspends sound while the clock reacquires,
     * then resumes the frozen transport at the new detected rate. */
    setup(); next_tick=0u; uint32_t saw_pause=0u, resumed=0u;
    uint32_t stop_before=br_engine_clock_stop_word();
    for (uint32_t b=0u;b<1000u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) {
            clock_event(0xf8u,next_tick);
            next_tick += b<500u ? 500000u : 250000u;
        }
        if (b==20u) clock_event(0xfau,now);
        block();
        assert(!br_clock_experiment.invalid);
        if (br_clock_experiment.suspect_pause) saw_pause=1u;
        if (saw_pause && br_playing && br_midi_clock_active) resumed=1u;
    }
    assert(saw_pause && resumed && br_playing);
    assert(br_midi_clock_bpm>=238u && br_midi_clock_bpm<=241u);
    {   /* The pause is counted in the word every build keeps (midi_clock_diag.h); it is not a failure. */
        uint32_t stop_after=br_engine_clock_stop_word();
        assert(((stop_after>>20)&15u) > ((stop_before>>20)&15u) || ((stop_before>>20)&15u)==15u);
        assert((stop_after&0xfffffu)==(stop_before&0xfffffu) && (stop_after>>24)==(stop_before>>24));
    }
    /* Local Stop during tempo reacquisition cancels automatic resume. */
    setup(); next_tick=0u; uint32_t cancelled=0u;
    for (uint32_t b=0u;b<800u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) {
            clock_event(0xf8u,next_tick);
            next_tick += b<400u ? 500000u : 250000u;
        }
        if (b==20u) clock_event(0xfau,now);
        block();
        if (!cancelled && br_clock_experiment.suspect_pause) {
            br_buttons(1u << BTN_PLAY); block(); cancelled=1u;
        }
        if (cancelled) assert(!br_playing);
    }
    assert(cancelled && br_midi_clock_active && !br_clock_experiment.suspect_pause);
    /* Source changes invalidate queued transport but retain notes, and
     * discard old USB receipts that foreground drains after the toggle. */
    setup();
    br_engine_midi_transport(0xfau); br_engine_note_on(0u, 65u, 100u);
    uint32_t old_generation=br_midi_clock_generation;
    br_engine_clock_source_changed(1000u);
    uint32_t queued=br_event_write;
    br_engine_clock_midi_event(0xfau,999u,old_generation);
    br_engine_clock_midi_event(0xf8u,999u,old_generation);
    assert(br_event_write==queued);
    block(); assert(!br_playing && br_live_count[0] == 1u);
    uint32_t new_epoch_tick=(uint32_t)((frame*24000000u)/FS);
    clock_event(0xfau,new_epoch_tick);
    clock_event(0xf8u,new_epoch_tick); block();
    assert(!br_playing && br_clock_experiment.wait_transport == 0xfau);
    setup(); old_generation=br_midi_clock_generation;
    br_midi_clock_enabled=0u; br_engine_clock_source_changed(UINT32_MAX-100u);
    queued=br_event_write;
    br_engine_clock_midi_event(0xfau,UINT32_MAX-101u,old_generation);
    assert(br_event_write==queued);
    /* CLOCK SOURCE OFF (and SEND) take no START, STOP or clock (owner, 7 Dec 2026). */
    clock_event(0xfau,20u); clock_event(0xf8u,21u); clock_event(0xfcu,22u);
    assert(br_event_write==queued);
    /* The current source epoch remains valid across arbitrarily long gaps
     * and timer wraps because classification uses receipt generation. */
    br_midi_clock_enabled=1u;
    clock_event(0xfau,20u);
    assert(br_event_write==queued+1u);
    br_midi_clock_enabled=0u;
    /* Different writable leads and Timer4 wrap preserve event ordering and
     * continuous phase. Absolute lead still requires device calibration. */
    for (uint32_t halves=0u; halves<=2u; halves+=2u) {
        setup_at(halves * BR_BLOCK, UINT32_MAX-1000000u);
        uint32_t next_offset=0u; uint64_t previous=0u; uint32_t started=0u;
        for (uint32_t b=0u;b<500u;++b) {
            uint32_t offset=(uint32_t)((frame*24000000u)/FS);
            while (next_offset<=offset) {
                clock_event(0xf8u,timer_origin+next_offset); next_offset+=500000u;
            }
            if (b==20u) clock_event(0xfau,timer_origin+offset);
            block(); assert(!br_clock_experiment.invalid);
            if (br_playing) {
                assert(br_clock_experiment.phase_q16>=previous);
                previous=br_clock_experiment.phase_q16; started=1u;
            }
        }
        assert(started && br_arp_state[0].step_count>5u);
    }
    /* Engine reinitialization must never make an old receipt generation
     * valid again after a project recall/diagnostic reinitialization. */
    setup(); old_generation=br_midi_clock_generation;
    br_engine_clock_source_changed(0u); br_engine_init();
    assert(br_midi_clock_generation != old_generation);
    queued=br_event_write;
    br_engine_clock_midi_event(0xfau,0u,old_generation);
    assert(br_event_write == queued);
    /* An unsupported SPP latch survives a DMA reanchor. */
    setup(); clock_event(0xf2u,0u); block();
    assert(br_clock_experiment.song_position == 0xf2u);
    br_engine_clock_dma_invalid();
    uint32_t edge=(uint32_t)((frame*24000000u)/FS);
    br_engine_clock_dma_edge(edge,half,lead_frames);
    assert(br_clock_experiment.song_position == 0xf2u);
    clock_event(0xfbu,edge); br_take_events();
    assert(!br_playing && br_clock_experiment.song_position == 0xf2u);
    /* The first event after more than six minutes of silence remains valid,
     * even across multiple Timer4 wraps. Advance DMA edges without expensive
     * DSP rendering, then inject at the actual new writable horizon. */
    setup(); br_clock_source_prev=1u;
    for (uint32_t i=0u;i<70000u;++i) {
        frame += BR_BLOCK; half ^= 1u;
        uint32_t tick=(uint32_t)((frame*24000000u)/FS);
        br_engine_clock_dma_edge(tick,half,lead_frames);
        assert(br_clock_experiment.anchor.valid);
    }
    br_clock_experiment.render_frame=br_clock_experiment.anchor.edge_frame+lead_frames;
    clock_event(0xf8u,(uint32_t)((frame*24000000u)/FS));
    block(); assert(!br_clock_experiment.invalid && br_clock_experiment.follower.have_tick);
    /* A duplicate during tempo probing must clear all probe state so a
     * subsequent valid input can acquire from a clean follower. */
    setup();
    br_clock_experiment.follower.probe_active=1u;
    br_clock_experiment.follower.probe_intervals=1u;
    br_clock_experiment.follower.multiple_run=2u;
    br_clock_experiment.follower.have_tick=1u;
    br_clock_experiment.follower.running=1u;
    br_clock_experiment.follower.probe_tick=0u;
    clock_event(0xf8u,0u); block();
    assert(br_clock_experiment.invalid && !br_clock_experiment.follower.probe_active &&
           !br_clock_experiment.follower.probe_intervals && !br_clock_experiment.follower.multiple_run);
    clock_event(0xf8u,(uint32_t)((frame*24000000u)/FS)); block();
    assert(br_clock_experiment.follower.have_tick);
    /* Repeated Start while playing waits for F8 and resets the sequencer
     * and ARP note order at the new start. */
    setup(); next_tick=0u;
    for (uint32_t b=0u;b<250u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
        if (b==20u) clock_event(0xfau,now);
        block();
    }
    assert(br_playing && br_arp_state[0].step_count>1u);
    uint32_t restart=(uint32_t)((frame*24000000u)/FS);
    while (next_tick<=restart) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
    clock_event(0xfau,restart); block(); assert(!br_playing);
    for (uint32_t b=0u;b<20u && !br_playing;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
        block();
    }
    assert(br_playing && br_step_pos[0]==0u && br_arp_state[0].step_count==1u);
    /* Two source toggles between audio blocks still invalidate old sync. */
    assert(br_playing);
    br_engine_clock_source_changed(0u); br_midi_clock_enabled=0u;
    br_engine_clock_source_changed(0u); br_midi_clock_enabled=1u;
    block();
    assert(!br_playing && !br_clock_experiment.enabled && !br_midi_clock_active);
    /* A rewind is a cue, never a transport command on its own. The clock
     * stays locked. Continue must not restore the old step or arpeggio. */
    assert(br_clock_message(0xf2u,1u,0u) == 0xf2u);
    assert(br_clock_message(0xf2u,0u,1u) == 0xf2u);
    assert(br_clock_message(0xf8u,0u,0u) == 0xf8u);
    for (uint32_t order=0u; order<4u; ++order) {
        uint32_t nt=0u, sent=UINT32_MAX, before;
        uint8_t zero=br_clock_message(0xf2u,0u,0u);
        setup(); steady(400u,&nt,&sent);
        assert(br_playing && br_midi_clock_active && br_arp_state[0].step_count>1u);
        while (nt<=ticks_now()) steady(1u,&nt,&sent);
        clock_event(0xfcu,ticks_now());
        if (order==3u) clock_event(0xf2u,ticks_now());
        block(); assert(!br_playing && br_midi_paused && br_midi_clock_active);
        before=br_engine_clock_stop_word();
        if (order==2u) clock_event(0xfau,ticks_now());
        clock_event(zero,ticks_now());
        block();
        assert(!br_playing && br_midi_clock_active && br_engine_clock_stop_word()==before);
        if (order!=2u) {
            steady(8u,&nt,&sent);
            assert(!br_playing && br_clock_experiment.song_position==BR_CLOCK_SPP_ZERO);
            while (nt<=ticks_now()) steady(1u,&nt,&sent);
            clock_event(order==1u ? 0xfau : 0xfbu,ticks_now());
        }
        while (nt>ticks_now()) { block(); assert(!br_playing); }
        clock_event(0xf8u,nt); block();
        assert(br_playing && br_midi_clock_active && !br_clock_experiment.song_position);
        assert(br_step_pos[0]==0u && br_arp_state[0].step_count==1u);
    }
    /* Unsupported Song Position stops and rejects Continue without losing
     * tempo. A fresh Start still plays on the very next pulse. */
    setup(); next_tick=0u;
    for (uint32_t b=0u;b<200u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
        if (b==20u) clock_event(0xfau,now);
        block();
    }
    assert(br_playing);
    uint32_t seek_time=(uint32_t)((frame*24000000u)/FS);
    clock_event(0xf2u,seek_time); clock_event(0xfbu,seek_time); block();
    assert(!br_playing && br_clock_experiment.song_position == 0xf2u && br_midi_clock_active);
    for (uint32_t b=0u;b<40u;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
        block(); assert(!br_playing);
    }
    uint32_t restart_now=(uint32_t)((frame*24000000u)/FS);
    while (next_tick<=restart_now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
    clock_event(0xfau,restart_now);
    for (uint32_t b=0u;b<6u && !br_playing;++b) {
        uint32_t now=(uint32_t)((frame*24000000u)/FS);
        while (next_tick<=now) { clock_event(0xf8u,next_tick); next_tick+=500000u; }
        block();
    }
    if (!(br_playing && !br_clock_experiment.song_position)) {
        fprintf(stderr,"SPP restart: playing=%u seek=%u invalid=%u active=%u pending=%u wait=%u follower_running=%u phase=%llu\n",br_playing,br_clock_experiment.song_position,br_clock_experiment.invalid,br_midi_clock_active,br_clock_experiment.follower.pending,br_clock_experiment.wait_transport,br_clock_experiment.follower.running,(unsigned long long)br_clock_experiment.phase_q16);
        assert(0);
    }
    /* Valid same-generation Start/clock received just before the first DMA
     * edge maps into the pre-roll, rather than a negative frame epoch. */
    br_app_init(); memset(&br_clock_experiment,0,sizeof br_clock_experiment);
    br_midi_clock_enabled=1u; br_engine_clock_source_changed(900u);
    clock_event(0xfau,950u); clock_event(0xf8u,960u);
    br_engine_clock_dma_edge(1000u,0u,BR_BLOCK);
    { int32_t out[BR_BLOCK*2u]={0}; assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK); }
    assert(!br_clock_experiment.invalid && br_clock_experiment.wait_transport==0xfau &&
           br_clock_experiment.follower.have_tick && !br_playing);
    /* CLOCK SOURCE = CLOCK: the tempo follows the clock, but START and STOP that arrive are left out; PLAY by
     * hand starts the sequencer on the next pulse, in step with the clock, and STOP by hand stops it. */
    {
        uint32_t nt, queued_hand;
        setup(); br_midi_clock_hand=1u;
        assert(!br_engine_clock_hand_start());                 /* no clock yet: nothing to start on */
        queued_hand=br_event_write;
        clock_event(0xfau,0u); clock_event(0xfbu,0u); clock_event(0xfcu,0u); clock_event(0xf2u,0u);
        clock_event(BR_CLOCK_SPP_ZERO,0u);
        assert(br_event_write==queued_hand);
        nt=0u;
        for (uint32_t b=0u;b<400u;++b) {                       /* 125 BPM: the follower locks, nothing plays */
            uint32_t now=(uint32_t)((frame*24000000u)/FS);
            while (nt<=now) { clock_event(0xf8u,nt); nt+=480000u; }
            if (b==100u) clock_event(0xfau,now);              /* a START that arrives does nothing */
            block(); assert(!br_playing && !br_clock_experiment.invalid);
        }
        assert(br_midi_clock_active);
        br_buttons(1u << BTN_PLAY);                            /* PLAY by hand */
        for (uint32_t b=0u;b<20u && !br_playing;++b) {
            uint32_t now=(uint32_t)((frame*24000000u)/FS);
            while (nt<=now) { clock_event(0xf8u,nt); nt+=480000u; }
            block();
        }
        assert(br_playing && br_clock_experiment.enabled && !br_clock_experiment.invalid);
        uint64_t phase0=br_clock_experiment.phase_q16;
        for (uint32_t b=0u;b<600u;++b) {                       /* a STOP that arrives does nothing either */
            uint32_t now=(uint32_t)((frame*24000000u)/FS);
            while (nt<=now) { clock_event(0xf8u,nt); nt+=480000u; }
            if (b==300u) clock_event(0xfcu,now);
            block(); assert(br_playing && !br_clock_experiment.invalid);
        }
        /* the sequencer ran at the clock's tempo: 600 blocks at 125 BPM are about 13.9 beats (24 pulses each) */
        {
            double beats=(double)(br_clock_experiment.phase_q16-phase0)/65536.0/24.0;
            double expect=600.0*BR_BLOCK/FS*125.0/60.0;
            assert(beats>expect*0.97 && beats<expect*1.03);
        }
        br_buttons(1u << BTN_PLAY); block();                   /* STOP by hand */
        assert(!br_playing && !br_clock_experiment.follower.running);
        br_buttons(1u << BTN_PLAY);                            /* and PLAY again */
        for (uint32_t b=0u;b<20u && !br_playing;++b) {
            uint32_t now=(uint32_t)((frame*24000000u)/FS);
            while (nt<=now) { clock_event(0xf8u,nt); nt+=480000u; }
            block();
        }
        assert(br_playing && !br_clock_experiment.invalid);
        br_midi_clock_hand=0u;
        printf("CLOCK: tempo from the clock, PLAY and STOP by hand ok\n");
    }
    /* A late audio block (owner, 7 Dec 2026): an overrunning half loses the next interrupt (or a dropped
     * block's edge goes by), or the interrupt is entered late. While following, the transport keeps running
     * and stays on the clock; a real break in the edges still stops it. */
    {
        uint32_t nt=0u, pulses=0u, started=0u, step_ticks=480000u;
        int64_t drift;
#define RIDE_BLOCKS(count) for (uint32_t b_=0u;b_<(count);++b_) { \
            uint32_t now=(uint32_t)((frame*24000000u)/FS); \
            while (nt<=now) { clock_event(0xf8u,nt); nt+=step_ticks; if (started) ++pulses; } \
            block(); }
#define ON_GRID() assert(br_clock_experiment.render_frame-br_clock_experiment.anchor.edge_frame==lead_frames)
        /* This test compares the locked follower's phase (frozen while
         * acquiring) before and after a lost interrupt. */
#define RIDE_START() do { setup(); nt=0u; started=0u; pulses=0u; \
            for (uint32_t b=0u;b<400u && (!br_playing || !br_midi_clock_active);++b) { \
                uint32_t now=(uint32_t)((frame*24000000u)/FS); \
                while (nt<=now) { clock_event(0xf8u,nt); nt+=step_ticks; } \
                if (b==60u) { clock_event(0xfau,now); } \
                block(); } \
            assert(br_playing && br_midi_clock_active && !br_clock_experiment.invalid); } while (0)
        RIDE_START();
        RIDE_BLOCKS(100u); ON_GRID();
        /* the follower's phase against the pulses that arrived: its offset before and after */
        drift=(int64_t)(br_clock_experiment.follower.phase_q16>>16)-(int64_t)pulses; started=1u;
        uint64_t last=br_clock_experiment.phase_q16;
        skip_edge=1u;                                     /* an overrunning half: the next edge is lost */
        RIDE_BLOCKS(1u);
        assert(br_playing && !br_clock_experiment.invalid && br_clock_experiment.anchor.valid);
        assert(br_clock_experiment.late_edges==2u); ON_GRID();
        RIDE_BLOCKS(60u);
        assert(br_playing && !br_clock_experiment.invalid && br_clock_experiment.late_edges==0u); ON_GRID();
        assert(br_clock_experiment.phase_q16>last); last=br_clock_experiment.phase_q16;
        edge_late=10000;                                  /* an interrupt entered 0.42 ms late */
        RIDE_BLOCKS(1u);
        assert(br_playing && !br_clock_experiment.invalid && br_clock_experiment.late_edges==1u); ON_GRID();
        RIDE_BLOCKS(300u);
        assert(br_playing && !br_clock_experiment.invalid && br_clock_experiment.phase_q16>last); ON_GRID();
        {
            int64_t now_drift=(int64_t)(br_clock_experiment.follower.phase_q16>>16)-(int64_t)pulses - drift;
            assert(now_drift>=-2 && now_drift<=2);         /* still on the clock, within two pulses */
        }
        /* 32 halves in a row are ridden out (here 16 lost interrupts), the next one is not */
        for (uint32_t k=0u;k<16u;++k) { skip_edge=1u; RIDE_BLOCKS(1u); ON_GRID(); }
        assert(br_playing && br_clock_experiment.late_edges==32u);
        edge_late=10000; RIDE_BLOCKS(1u);
        assert(!br_playing && br_clock_experiment.invalid);
        /* the stop names itself (midi_clock_diag.h): an ANCHOR failure, from the ride-out's limit */
        assert(((br_engine_clock_stop_word()>>24)&31u)==BR_CLOCK_FAIL_ANCHOR && (br_engine_clock_stop_word()>>29)==BR_CLOCK_ANCHOR_LATE);
        /* fail closed: an early interrupt; one past the late limit; the same half at the ordinary time; two
         * and three edges unseen; the same half one half late and then past the limit */
        static const int32_t late[7]={-10000, 80000, 0, 0, 0, 80000, 0};
        static const unsigned skips[7]={0u, 0u, 0u, 2u, 3u, 1u, 0u};
        for (uint32_t k=0u;k<7u;++k) {
            RIDE_START();
            if (k==2u) {                                  /* the same half again, at the ordinary time */
                int32_t out[BR_BLOCK*2u]={0};
                assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK);
                frame+=BR_BLOCK;
                br_engine_clock_dma_edge(timer_origin+(uint32_t)((frame*24000000u)/FS),half,lead_frames);
            } else if (k==6u) {                           /* the other half, two halves late: ambiguous */
                edge_late=(int32_t)(2u*(uint32_t)(((uint64_t)BR_BLOCK*24000000u)/FS)); RIDE_BLOCKS(1u);
            } else { edge_late=late[k]; skip_edge=skips[k]; RIDE_BLOCKS(1u); }
            assert(!br_playing && br_clock_experiment.invalid);
        }
        /* a fast arpeggio through many lost interrupts: 1/32 at 300 BPM with swing 77 has steps of about
         * 10 ms, so the block after a lost half (11.6 ms of clock) can hold two onsets (about 3 % of the
         * time, so 150 of them); the grid restarts instead of stopping the transport. They come about
         * 0.1 to 0.2 s apart, as isolated overruns do: each leaves the sequencer's tracks a half behind,
         * which they make up at most a sixteenth of a step per step (fm1_mcs_next), so lost halves
         * packed closer than that (a unit overrunning on one half in seven for seconds) put a track a
         * quarter behind and stop the transport, as a clock that far off would. */
        step_ticks=200000u; RIDE_START();
        br_part[0].arp_rate=4u;                           /* 1/32 */
        RIDE_BLOCKS(100u);
        uint32_t steps_before=br_arp_state[0].step_count; uint64_t frame_before=frame;
        for (uint32_t k=0u;k<150u;++k) {
            skip_edge=1u; RIDE_BLOCKS(18u + (k*7u)%13u);
            if (!(br_playing && !br_clock_experiment.invalid)) {
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
                fprintf(stderr,"fast arpeggio stopped at lost half %u: last failure %u, late halves %u, playing %u, invalid %u\n",
                        k, (unsigned)br_clock_last_failure, (unsigned)br_clock_experiment.late_edges,
                        (unsigned)br_playing, (unsigned)br_clock_experiment.invalid);
#endif
                assert(0);
            }
            ON_GRID();
        }
        RIDE_BLOCKS(100u);
        {   /* 1/32 at 300 BPM is 40 steps a second; each lost half may cost the onset that fell in it */
            uint32_t got=br_arp_state[0].step_count-steps_before;
            uint32_t expect=(uint32_t)((frame-frame_before)*40u/FS);
            printf("fast arpeggio through 150 lost interrupts: %u steps, %u expected without loss\n", got, expect);
            /* an onset that fell in a half nobody heard is dropped: about one lost half in four at this rate */
            assert(br_playing && !br_clock_experiment.invalid && got+60u>=expect && got<=expect+2u);
        }
        step_ticks=480000u;
#undef RIDE_START
#undef ON_GRID
#undef RIDE_BLOCKS
        printf("late audio blocks ridden out, real breaks still stop ok\n");
    }
    puts("MIDI timestamp-to-engine host prototype checks passed");
    return 0;
}
