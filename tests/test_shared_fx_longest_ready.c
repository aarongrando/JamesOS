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

int main(void)
{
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
