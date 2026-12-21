/* Exercise the real ready selector without a device or DSP rendering. */
#define BR_FX_GLOBAL_DELAY 1
#define main shared_fx_fixture_main
#include "test_preflight_retry_engine.c"
#undef main

static void job(uint32_t i, uint32_t kind, uint32_t cost, uint32_t affinity)
{
    br_audio_source_job_t *j = &br_audio_source_jobs[i];
    memset(j, 0, sizeof *j);
    j->kind = kind; j->cost_hint = cost; j->affinity_core = affinity;
    j->predecessor = j->predecessor2 = j->predecessor3 = j->predecessor4 = UINT32_MAX;
}
static uint32_t select_job(uint32_t core)
{
    uint32_t deadline_hit = 999u;
    uint32_t r = br_audio_source_queue_select_ready(3u, core, &deadline_hit);
    assert(!deadline_hit); return r;
}
/* A short measured track tail must not outrank an independent return
 * merely because its stage count gives it a higher cold-start floor. */
static void measured_tail(void)
{
    setup();
    memset(br_audio_fusion_job_history, 0, sizeof br_audio_fusion_job_history);
    br_effective_sound[0].delay = br_effective_sound[0].reverb = 1u;
    br_env[0].stage = BR_ENV_SUSTAIN;
    br_gd_run = 1u;
    assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == 9u);
    br_audio_source_jobs[9] = br_audio_source_jobs[8];
    br_audio_source_jobs[0].kind = BR_AUDIO_JOB_TRACK_SOURCE;
    job(8u, BR_AUDIO_JOB_TRACK_FX, 0u, UINT32_MAX);
    br_audio_source_job_t *tail = &br_audio_source_jobs[8];
    tail->predecessor = 0u;
    tail->frames = BR_BLOCK;
    tail->output = bus[0];
    br_audio_fusion_cost_hints(10u);
    uint32_t chain = br_audio_source_jobs[0].cost_hint;
    uint32_t floor = br_audio_fusion_robust_activity_floor(tail);
    assert(floor > 15000u && tail->cost_hint == floor);
    br_audio_fusion_job_history_t *h = &br_audio_fusion_job_history[0][1][1];
    h->signature = br_audio_fusion_job_signature(tail);
    h->samples[0] = h->samples[1] = 8u;
    h->average_ticks[0] = 2700u;
    h->average_ticks[1] = 3000u;
    h->has_last_core = 1u;
    h->last_core = 0u;
    br_audio_fusion_cost_hints(10u);
    assert(br_audio_source_jobs[0].cost_hint == chain && tail->cost_hint == 3000u);
    for (uint32_t i = 0u; i < 8u; ++i) br_audio_source_jobs[i].state = 2u;
    br_audio_source_jobs[9].cost_hint = 15000u;
    uint32_t deadline;
    assert(br_audio_source_queue_select_ready(10u, 0u, &deadline) == 9u);
    br_audio_fusion_cost_hints(9u); /* no independent return */
    assert(br_audio_source_jobs[0].cost_hint == chain && tail->cost_hint == floor);
    h->average_ticks[1] = 21000u;
    br_audio_fusion_cost_hints(10u);
    assert(tail->cost_hint == 21000u && br_audio_source_jobs[0].cost_hint == chain - floor + 21000u);
    h->signature ^= 1u;
    br_audio_fusion_cost_hints(10u);
    assert(br_audio_source_jobs[0].cost_hint == chain && tail->cost_hint == floor);
    memset(br_audio_fusion_job_history, 0, sizeof br_audio_fusion_job_history);
}

static void split_edges(void)
{
    setup();
    br_audio_source_fx_fusion_active = 1u;
    br_audio_split_state[0] = 0u;
    br_fx_job_cost[0] = UINT32_MAX;
    assert(!br_audio_split_track(0u, BR_BLOCK));
    br_fx_job_cost[0] = BR_AUDIO_SPLIT_ON_TICKS;
    assert(!br_audio_split_track(0u, BR_BLOCK));
    ++br_fx_job_cost[0];
    assert(!br_audio_split_track(0u, BR_BLOCK - 1u));
    assert(br_audio_split_track(0u, BR_BLOCK));
    br_fx_job_cost[0] = BR_AUDIO_SPLIT_OFF_TICKS;
    assert(br_audio_split_track(0u, BR_BLOCK));
    --br_fx_job_cost[0];
    assert(!br_audio_split_track(0u, BR_BLOCK));
    br_fx_job_cost[0] = 0u;
}

/* With all three effects split, the four drum lanes and independent
 * return still have to fit and retain their exact dependencies. */
static void full_queue(void)
{
    setup();
    br_gd_run = 1u;
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p)
        br_fx_job_cost[p] = BR_AUDIO_SPLIT_ON_TICKS + 1u;
    assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == 12u);
    br_audio_source_queue.count = 12u;
    assert(br_audio_source_graph_layout(bus, BR_BLOCK, 12u, br_audio_source_queue.deadline_tick));
    br_audio_source_job_t lane = br_audio_source_jobs[3];
    assert(lane.kind == BR_AUDIO_JOB_SOURCE);
    lane.activity_class = 1u;
    assert(br_audio_fusion_robust_activity_floor(&lane) ==
           (BR_AUDIO_FM1_SCHEDULER ? 4608u : 3584u) * (BR_BLOCK / BR_AUDIO_NATIVE_RENDER_MAX));
    assert(br_audio_source_jobs[7].kind == BR_AUDIO_JOB_KIT_FINALIZE);
    assert(br_audio_source_jobs[11].kind == BR_AUDIO_JOB_SHARED_REVERB);
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) {
        assert(br_audio_source_jobs[p].kind == BR_AUDIO_JOB_TRACK_SOURCE);
        assert(br_audio_source_jobs[8u + p].kind == BR_AUDIO_JOB_TRACK_FX);
        assert(br_audio_source_jobs[8u + p].predecessor == p);
        br_fx_job_cost[p] = BR_AUDIO_SPLIT_OFF_TICKS - 1u;
    }
    assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == 9u);
    for (uint32_t p = 0; p < BR_SYNTH_PARTS; ++p) {
        assert(br_audio_source_jobs[p].kind == BR_AUDIO_JOB_FUSED_TRACK);
        br_fx_job_cost[p] = 0u;
    }
}

static uint32_t layout_ok(uint32_t count)
{
    return br_audio_source_graph_layout(bus, BR_BLOCK, count, br_audio_source_queue.deadline_tick);
}

/* The exact shape must reject every malformed descriptor even when the
 * queue does not use a fixed plan. Change just one field at a time. */
static void check_descriptors(uint32_t count)
{
    br_audio_source_queue.count = count;
    assert(br_audio_worker_source_queue_context_valid(&br_audio_source_queue));
    assert(layout_ok(count));
    for (uint32_t i = 0; i < count; ++i) {
        br_audio_source_job_t *j = &br_audio_source_jobs[i];
        br_audio_source_job_t saved = *j;
#define REJECT(change) do { change; assert(!layout_ok(count)); *j = saved; } while (0)
        REJECT(j->frames = 0u);
        REJECT(j->frames += 1u);
        REJECT(j->output = 0);
        REJECT(j->part = BR_PARTS);
        REJECT(j->kind = BR_AUDIO_JOB_KIND_LIMIT);
        REJECT(j->lane_mask ^= 1u);
        REJECT(j->predecessor ^= 1u);
        REJECT(j->predecessor2 ^= 1u);
        REJECT(j->predecessor3 ^= 1u);
        REJECT(j->predecessor4 ^= 1u);
#undef REJECT
    }
    br_audio_source_queue.fixed_plan_active = 1u;
    assert(!layout_ok(count));  /* no assignments */
    br_audio_source_queue.fixed_plan_active = 0u;
    assert(layout_ok(count));
}

/* The four-lane FM-1 omits the two-group planner. Check the actual
 * job counts for all split masks, with and without the independent FX
 * return, and for short blocks that cannot take either kind of tail. */
static void four_lane_counts(void)
{
    for (unsigned kit = 0; kit < 2; ++kit)
        for (unsigned fx = 0; fx < 2; ++fx)
            for (unsigned split = 0; split < 8; ++split) {
                setup();
                br_mode[BR_DRUM_PART] = kit ? 4u : 0u;
                br_gd_run = fx;
                unsigned expected = kit ? 8u + fx : 4u;
                for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) {
                    unsigned on = (split >> p) & 1u;
                    br_fx_job_cost[p] = on ? BR_AUDIO_SPLIT_ON_TICKS + 1u : 0u;
                    if (kit) expected += on;
                }
                assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == expected);
                if (kit) check_descriptors(expected);
                assert(br_audio_build_fusion_jobs(bus, BR_BLOCK / 2u) == (kit ? 8u : 4u));
            }
    br_gd_run = 0u;
    for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) br_fx_job_cost[p] = 0u;
}

int main(void)
{
    four_lane_counts();
    split_edges();
    full_queue();
    measured_tail();
    /* Delay alone also consumes the previous block. A second return
     * shares that same job, even when every track stays fused. */
    setup();
    br_gd_run = 1u;
    assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == 9u);
    assert(br_audio_source_jobs[8].kind == BR_AUDIO_JOB_SHARED_REVERB);
    assert(br_gd_separate_seq == br_fx_block_seq);
    br_gr_run = br_gr_key_valid = 1u;
    ++br_fx_block_seq;
    assert(br_audio_build_fusion_jobs(bus, BR_BLOCK) == 9u);
    assert(br_gd_separate_seq == br_fx_block_seq && br_gr_separate_seq == br_fx_block_seq);
    br_audio_source_queue.count = 9u;
    assert(br_audio_source_graph_layout(bus, BR_BLOCK, 9u, br_audio_source_queue.deadline_tick));

    ticks = 100u;
    br_audio_source_queue.deadline_tick = 100000u;
    br_audio_source_fx_fusion_active = 1u;
    for (uint32_t i = 0; i < 3; ++i) job(i, BR_AUDIO_JOB_SOURCE, 0u, UINT32_MAX);
    assert(select_job(0u) == 0u);
    br_audio_source_jobs[0].state = 1u;
    assert(select_job(0u) == 1u);
    br_audio_source_jobs[2].cost_hint = 1u;
    assert(select_job(0u) == 2u);
    job(0u, BR_AUDIO_JOB_SHARED_REVERB, 1000u, 0u);
    job(1u, BR_AUDIO_JOB_TRACK_FX, 800u, 1u);
    job(2u, BR_AUDIO_JOB_SOURCE, 10u, UINT32_MAX);
#if BR_AUDIO_SHARED_FX_LONGEST_READY
    assert(select_job(1u) == 0u); /* shared job wins against shorter affinity */
#else
    assert(select_job(1u) == 1u); /* baseline retains affinity within 25% */
#endif
    assert(select_job(0u) == 0u);
    br_audio_source_jobs[1].cost_hint = 1000u;
    assert(select_job(1u) == 1u); /* ties still honor affinity */
    br_audio_source_jobs[1].cost_hint = 1100u;
    assert(select_job(1u) == 1u); /* longer track job remains LPT */
    br_audio_source_jobs[1].cost_hint = 800u;
    br_audio_source_jobs[0].predecessor = 2u;
    assert(select_job(1u) == 1u); /* cannot run shared job before dependency */
    br_audio_source_jobs[0].predecessor = UINT32_MAX;
    br_audio_source_jobs[0].state = 1u;
    assert(select_job(1u) == 1u); /* cannot re-claim running job */
    br_audio_source_jobs[0].state = 0u;
    job(2u, BR_AUDIO_JOB_KIT_FINALIZE, 1u, UINT32_MAX);
    assert(select_job(1u) == 2u); /* finalizer always wins when ready */
    br_audio_source_jobs[2].predecessor = 1u;
#if BR_AUDIO_SHARED_FX_LONGEST_READY
    assert(select_job(1u) == 0u);
#else
    assert(select_job(1u) == 1u);
#endif
    /* Captured 3320 peak: at C1's ready scan, reverb and two track FX
     * jobs are ready, while the kit finalizer still awaits C0's last lane. */
    job(0u, BR_AUDIO_JOB_SHARED_REVERB, 20618u, 0u);
    job(1u, BR_AUDIO_JOB_TRACK_FX, 16384u, 1u);
    job(2u, BR_AUDIO_JOB_TRACK_FX, 16384u, 1u);
#if BR_AUDIO_SHARED_FX_LONGEST_READY
    assert(select_job(1u) == 0u);
#else
    assert(select_job(1u) == 1u);
#endif
    br_audio_source_fx_fusion_active = 0u;
    assert(select_job(1u) == 0u); /* non-fused selector retains first-ready order */
    puts("PASS: shared FX longest-ready selector");
    return 0;
}
