#ifndef BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_FUSION_FOUR_WAY_KIT 1
#endif
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS 4u
#else
#define BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS 2u
#endif
#if defined(FM1_DEVICE)
#include "../hal/fm1_time.h"
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
volatile uint32_t br_diagnostic_synth_ticks;
#endif
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
volatile uint32_t br_tail_stamp[BR_TAIL_STAMPS];
volatile uint32_t br_gap_stamp[BR_GAP_STAMPS];
#endif
static uint32_t br_diagnostic_source_cost[4][BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS];
#if defined(BR_CPU1_AUDIO)
#include "../hal/fm1_cpu1_worker.h"
volatile uint32_t br_audio_source_worker_fault;
/* Read-only record of worker faults for 0xB2 (every build level): the first and
 * the last fault site (BR_AUDIO_FAULT_*, instrument.h) and the master-stream wait
 * budget in ticks at the last stream fault. Never cleared before a reboot. */
volatile uint32_t br_audio_fault_site[3];
#endif
#endif
#if (defined(BR_DIAGNOSTIC_TEST) || defined(BR_SOURCE_QUEUE_TEST)) && \
    !defined(FM1_DEVICE)
/* Host protocol tests seed the existing producer storage. This does not add
 * target storage; production keeps the array under FM1_DEVICE above. */
static uint32_t br_diagnostic_source_cost[4][BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS];
#endif
#if defined(BR_SOURCE_QUEUE_TEST) && !defined(FM1_DEVICE)
#include "../hal/fm1_cpu1_worker.h"
#endif
#if defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST) || \
    defined(BR_SOURCE_QUEUE_TEST)
/* Per-part scratch for source job timing. */
static uint32_t br_diagnostic_part_synth_ticks[4][BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS];
#endif
#if defined(BR_SOURCE_QUEUE_TEST) && !defined(FM1_DEVICE)
volatile uint32_t br_audio_source_worker_fault;
#endif
/* SPDX-License-Identifier: GPL-3.0-only */
/* Main-loop events become sound only in the audio interrupt. */
#include "instrument.h"
#include "instrument_glide.h"
#include "instrument_lpg.h"
#include "instrument_math.h"
/* BR_COLD_SIZE marks a function that runs per event, per step or at most once per part
 * per audio block, never per sample, and is called only from such code (or from another
 * BR_COLD_SIZE / BR_POLY_COLD function): minsize compiles it for size inside this -O3 unit.
 * Unlike BR_POLY_COLD it does not force noinline. Same configuration as BR_POLY_COLD
 * (both instruments, product.h).
 * Never apply it to a helper that a render loop or any non-cold caller also calls: the
 * attribute changes how the helper is simplified and inlined into those callers too. */
#if BR_POLY_SIZE_CONSTRAINED && defined(__clang__)
#define BR_COLD_SIZE __attribute__((minsize))
#else
#define BR_COLD_SIZE
#endif
#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
#include "pattern_publication_irq.h"
#include "pattern_bar_clock.h"
/* Experimental single-core IRQ handoff; target validation is mandatory. */
#if defined(FM1_DEVICE) && FM1_DEVICE
#define BR_PATTERN_BSS __attribute__((section(".bss.pattern_transport")))
#define BR_PATTERN_DATA __attribute__((section(".data.pattern_transport")))
#else
#define BR_PATTERN_BSS
#define BR_PATTERN_DATA
#endif
static br_pattern_irq_publication *br_pattern_host_publication BR_PATTERN_BSS;
static const br_pattern_snapshot *br_pattern_host_snapshot BR_PATTERN_BSS;
static fm1_pattern_bar_clock br_pattern_host_clock BR_PATTERN_BSS;
static unsigned br_pattern_host_due BR_PATTERN_BSS;
static uint32_t br_pattern_host_until BR_PATTERN_BSS;   /* frames from the block's start to the bar line that is due */
static unsigned br_pattern_host_retired BR_PATTERN_DATA = BR_PATTERN_IRQ_NO_SLOT;
static volatile uint32_t br_pattern_host_bars BR_PATTERN_BSS;
static volatile uint32_t br_pattern_host_error BR_PATTERN_BSS;
static volatile uint32_t br_pattern_irq_gate BR_PATTERN_BSS;
static volatile uint32_t br_pattern_irq_return_request BR_PATTERN_BSS;
static volatile uint32_t br_pattern_irq_foreground_busy BR_PATTERN_BSS;
static volatile uint32_t br_pattern_irq_late_blocks BR_PATTERN_BSS;
static uint32_t br_pattern_irq_internal_quarter BR_PATTERN_BSS;
#undef BR_PATTERN_BSS
#undef BR_PATTERN_DATA
static void br_pattern_host_reset_clock(void);
static void br_pattern_host_clock_shift(uint64_t shift);
#define BR_PLAY_FIELD(p, f) (br_pattern_host_snapshot ? br_pattern_host_snapshot->f[p] : br_part[p].f)
#define BR_PLAY_STEP(p, i) (br_pattern_host_snapshot ? br_pattern_host_snapshot->step[p][i] : br_part[p].step[i])
#define BR_PLAY_META(name, a, b) (br_pattern_host_snapshot ? br_pattern_host_snapshot->name[a][b] : br_seq_##name[a][b])
#define BR_PLAY_LOCKS (br_pattern_host_snapshot ? (const uint32_t *)(const void *)br_pattern_host_snapshot->kit_note : BR_PLOCK_LIVE)
BR_COLD_SIZE static inline int32_t br_play_micro(uint32_t p, uint32_t i, uint32_t l)
{ return !br_pattern_host_snapshot ? br_step_micro_get(p,i,l) : p == BR_DRUM_PART ? br_pattern_host_snapshot->kit_micro[i][l] : br_pattern_host_snapshot->synth_micro[p][i]; }
BR_COLD_SIZE static inline uint32_t br_play_condition(uint32_t p, uint32_t i, uint32_t l)
{ return !br_pattern_host_snapshot ? br_step_condition_get(p,i,l) : p == BR_DRUM_PART ? br_pattern_host_snapshot->kit_condition[i][l] : br_pattern_host_snapshot->synth_condition[p][i]; }
BR_COLD_SIZE static inline uint32_t br_play_length(uint32_t p, uint32_t i, uint32_t l)
{ uint32_t n; if (!br_pattern_host_snapshot) return br_step_length_get(p,i,l); n = p == BR_DRUM_PART ? br_pattern_host_snapshot->kit_length[i][l] : br_pattern_host_snapshot->synth_length[p][i]; return p != BR_DRUM_PART && !n ? BR_STEP_LENGTH_DEFAULT : n; }
BR_COLD_SIZE static inline uint32_t br_play_pitch(uint32_t p, uint32_t i, uint32_t l)
{ uint32_t n; if (!br_pattern_host_snapshot) return br_step_note_get(p,i,l); n = br_pattern_host_snapshot->kit_pitch[i][l]; return n >= 36u && n <= 84u ? n : BR_STEP_PITCH_DEFAULT; }
#else
#define BR_PLAY_FIELD(p, f) br_part[p].f
#define BR_PLAY_STEP(p, i) br_part[p].step[i]
#define BR_PLAY_META(name, a, b) br_seq_##name[a][b]
#define BR_PLAY_LOCKS BR_PLOCK_LIVE
#define br_play_micro br_step_micro_get
#define br_play_condition br_step_condition_get
#define br_play_length br_step_length_get
#define br_play_pitch br_step_note_get
#endif
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
#include "midi_clock_scheduler.h"
#include "midi_clock_arp.h"
#include "midi_clock.h"
#include "midi_clock_timeline.h"
#include "midi_clock_diag.h"
#endif
#include "../hal/fm1_cpu1_worker_ownership.h"
#include "audio_deadline.h"
#include "instrument_kit_source_controls.h"
#include "../hal/fm1_runtime_trace.h"
#ifndef BR_AUDIO_KIT_BYPASS_KEY_ELISION
#define BR_AUDIO_KIT_BYPASS_KEY_ELISION 0
#endif
#if BR_AUDIO_KIT_BYPASS_KEY_ELISION != 0 && BR_AUDIO_KIT_BYPASS_KEY_ELISION != 1
#error "BR_AUDIO_KIT_BYPASS_KEY_ELISION must be 0 or 1"
#endif
#ifndef BR_AUDIO_KIT_FINALIZE_SINGLE_KEY
#define BR_AUDIO_KIT_FINALIZE_SINGLE_KEY 0
#endif
#if BR_AUDIO_KIT_FINALIZE_SINGLE_KEY != 0 && BR_AUDIO_KIT_FINALIZE_SINGLE_KEY != 1
#error "BR_AUDIO_KIT_FINALIZE_SINGLE_KEY must be 0 or 1"
#endif
#if defined(FM1_DEVICE) && FM1_RUNTIME_CHUNK_PROFILE
#define BR_AUDIO_RUNTIME_TRACE_ENABLED 1
#else
#define BR_AUDIO_RUNTIME_TRACE_ENABLED 0
#endif
#ifdef BR_SPLIT_AUDIO
#include "../hal/fm1_fault_diag.h"
#include "../hal/fm1_memory_sync.h"
#endif
#ifndef BR_SPLIT_AUDIO
/* A monolithic source build has no deferred source pipeline. */
#define br_pipeline_enabled 0u
#endif
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
#include "../plaits/plaits_c_api.h"
#include "../plaits_kit/plaits_kit_c_api.h"
#endif
#include "instrument_drums.h"
/* Every track uses Plaits only: the synth tracks its models, the drum track its kit. */
/* These small audio tables share the ordinary startup data copy.
 * Keep the generated filter tables in the same section without changing
 * their generator or the clock leaf at the start of .data. */
#ifndef BR_CONTROL_RAM
#define BR_CONTROL_RAM 0
#endif
#if BR_CONTROL_RAM
#define BR_CONTROL_TABLE __attribute__((section(".data.br_control")))
#else
#define BR_CONTROL_TABLE
#endif
#include "instrument_filter.c"
#include "instrument_level_smoothing.h"
static br_level_slew_t br_level_slew[BR_PARTS];
static br_level_block_t br_level_block[BR_PARTS];
BR_POLY_COLD static void br_level_apply(uint32_t part, int32_t *row, int32_t *key, uint32_t n)
{
    const br_level_block_t *b = &br_level_block[part];
    if (!b->active) return;
    int32_t gain = b->start, error = 0;
    int32_t rem = b->remainder < 0 ? -b->remainder : b->remainder;
    int32_t sign = b->remainder < 0 ? -1 : 1;
    for (uint32_t i = 0; i < n; ++i) {
        if (gain != 32768) {
            row[i] = br_filter_mul_q15(row[i], (uint32_t)gain);
            if (key) key[i] = br_filter_mul_q15(key[i], (uint32_t)gain);
        }
        if (i < b->frames) {
            gain += b->step; error += rem;
            if (error >= (int32_t)b->frames) { gain += sign; error -= (int32_t)b->frames; }
        }
    }
}

#include "instrument_modulation.c"
#ifndef RING_PUBLISH
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#endif

#define BR_EVENT_CAP 64u
#define BR_EVENT_MASK (BR_EVENT_CAP - 1u)
#define BR_EVENT_ON 1u
#define BR_EVENT_OFF 2u
#define BR_EVENT_STOP 3u
static void br_arp_reset(void);
#define BR_SEQ_TRACKS (BR_SYNTH_PARTS + BR_DRUM_LANES)
#define BR_ENV_OFF 0u
#define BR_ENV_ATTACK 1u
#define BR_ENV_DECAY 2u
#define BR_ENV_SUSTAIN 3u
#define BR_ENV_RELEASE 4u
#define BR_KIT_LANES_A 0x03u /* Logical kick and snare lanes. */
#define BR_KIT_LANES_B 0x0cu /* Logical hat and cymbal/percussion lanes. */
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_KIT_JOB_LANES BR_DRUM_LANES
#else
#define BR_AUDIO_KIT_JOB_LANES 2u
#endif

/* Experiment switch, selectable by a candidate's compile flags. */
#ifndef BR_IDLE_SKIP_COMP_KEY_CLEAR
#define BR_IDLE_SKIP_COMP_KEY_CLEAR 1
#endif
#ifndef BR_IDLE_SKIP_KIT_LANES
#define BR_IDLE_SKIP_KIT_LANES 1
#endif
#define BR_AUDIO_NATIVE_RENDER_MAX 32u

/* Constant Q6 preset calibration, bounded by full-velocity macro sweeps. */
static const BR_CONTROL_TABLE uint16_t br_audio_preset_gain_q6[BR_PRESET_COUNT] = {
    39u, 20u, 51u, 37u, 58u, 18u, 47u, 34u, 58u, 31u, 18u, 31u, 25u,
    83u, 65u, 31u, 40u, 41u, 58u, 46u, 45u, 32u, 52u, 121u, 61u, 25u,
    25u, 27u, 83u, 64u, 94u, 65u, 76u, 64u, 58u, 60u, 58u, 37u, 30u,
    54u, 80u, 61u, 71u, 59u, 60u, 110u, 25u, 255u, 59u, 84u, 84u, 55u,
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    /* The 24 models and the engine kit, calibrated from device recordings of each model at C5 on a neutral
     * patch (audit/neutral.json): every sustained model lands near -21 dBFS RMS, and no model peaks above
     * -9 dBFS. Q6 so 64 is unity; values above 255 need the 16-bit table. */
    171u, 101u, 69u, 82u, 114u, 89u, 278u, 112u, 134u, 237u, 113u, 158u, 185u,
    162u, 98u, 142u, 186u, 142u, 208u, 215u, 165u, 58u, 58u, 58u, 57u,
#endif
};

BR_POLY_COLD static uint32_t br_audio_preset_gain(uint32_t preset)
{
    return preset < BR_PRESET_COUNT ? br_audio_preset_gain_q6[preset] : 64u;
}

/* Keep the distribution FM-1 queue policy testable on the host without
 * placing the host's functions in device RAM sections. */
#ifndef BR_AUDIO_FM1_SCHEDULER
#define BR_AUDIO_FM1_SCHEDULER BR_CONTROL_RAM
#endif
#ifndef BR_AUDIO_SHARED_FX_LONGEST_READY
#define BR_AUDIO_SHARED_FX_LONGEST_READY 0
#endif
#if BR_AUDIO_SHARED_FX_LONGEST_READY != 0 && BR_AUDIO_SHARED_FX_LONGEST_READY != 1
#error "BR_AUDIO_SHARED_FX_LONGEST_READY must be 0 or 1"
#endif
#ifndef BR_AUDIO_FUSION_JOB_TIMING_DIAG
#define BR_AUDIO_FUSION_JOB_TIMING_DIAG 0
#endif
#ifndef BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG
#define BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG 0
#endif
#ifndef BR_AUDIO_FUSION_STAGE_TIMING_DIAG
#define BR_AUDIO_FUSION_STAGE_TIMING_DIAG 0
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG && !BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG
#undef BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG
#define BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG 0
#endif
#if BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG && !BR_AUDIO_FUSION_JOB_TIMING_DIAG
#undef BR_AUDIO_FUSION_JOB_TIMING_DIAG
#define BR_AUDIO_FUSION_JOB_TIMING_DIAG 0
#endif
#ifndef BR_AUDIO_FUSION_EWMA_SCHEDULER
#define BR_AUDIO_FUSION_EWMA_SCHEDULER 1
#endif
#ifndef BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE
#define BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE 1
#endif
#ifndef BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE
#define BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE 1
#endif
#ifndef BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE
#define BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE 1
#endif
#ifndef BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE
#define BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE 1
#endif
#ifndef BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
#define BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE 1
#endif
/* Independently gated fixed-eight planner optimization. The hint pass seals
 * snapshots before planning and before any worker can consume lane state. */
#if 1 != 0 && \
    1 != 1
#error "BR_AUDIO_FUSION_KIT_LANE_ACTIVITY_CLASS must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE != 0 && \
    BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE != 1
#error "BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE != 0 && \
    BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE != 1
#error "BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE && \
    !BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
#error "cold-render signatures require pre-dispatch snapshot reuse"
#endif
#if BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE != 0 && \
    BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE != 1
#error "BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE != 0 && \
    BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE != 1
#error "BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE != 0 && \
    BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE != 1
#error "BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE && \
    !(BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE || \
      BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE || \
      BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE)
#error "signature snapshot reuse requires a signature snapshot"
#endif
#ifndef BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
#define BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR 1
#endif
#ifndef BR_AUDIO_FUSION_GUARDED_HISTORY_PAD_DIVISOR
#define BR_AUDIO_FUSION_GUARDED_HISTORY_PAD_DIVISOR 8u
#endif
#if BR_AUDIO_FUSION_GUARDED_HISTORY_PAD_DIVISOR < 1u
#error "guarded history padding divisor must be nonzero"
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR && !BR_AUDIO_FUSION_ACTIVITY_EWMA
#error "robust fusion costs require activity-aware job classification"
#endif
#if BR_AUDIO_FUSION_ACTIVITY_EWMA && !BR_AUDIO_FUSION_EWMA_SCHEDULER
#error "activity-aware costs require the whole-job EWMA scheduler"
#endif
#ifndef BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
#define BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN 1
#endif
#if 1 != 0 && \
    1 != 1
#error "BR_AUDIO_FUSION_LAZY_FX_COST_GETTER must be 0 or 1"
#endif
#if 1 != 0 && \
    1 != 1
#error "BR_AUDIO_FIXED_PLAN_SKIP_DUPLICATE_DISABLE must be 0 or 1"
#endif
#ifndef BR_AUDIO_FUSION_FIXED8_HISTORY_MIN_OBSERVATIONS
#define BR_AUDIO_FUSION_FIXED8_HISTORY_MIN_OBSERVATIONS 2u
#endif
#ifndef BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS
#define BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS 1024u
#endif
#if BR_AUDIO_FIXED8_PLAN_DIAGNOSTIC_V2 && \
    (!BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN || !BR_AUDIO_FUSION_JOB_TIMING_DIAG)
#error "fixed-eight plan diagnostic requires the history planner and job timing"
#endif
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN != 0 && \
    BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN != 1
#error "BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN must be 0 or 1"
#endif
#if BR_AUDIO_FUSION_FIXED8_HISTORY_MIN_OBSERVATIONS < 1u
#error "BR_AUDIO_FUSION_FIXED8_HISTORY_MIN_OBSERVATIONS must be positive"
#endif
#if BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS < 1u
#error "BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS must be positive"
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN && \
    (!BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN)
#error "foreground fixed-eight planning requires the validated 8-job planner and gain gate"
#endif

/* Optional cold-start Modal Plaits source prior. This is used only on the
 * history-miss path; learned per-core EWMA costs continue to take precedence.
 */
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG && \
    !(BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER)
#error "failure-job profile requires the existing per-job timing path"
#endif
#define BR_AUDIO_C1_LATE_OWNER_KNOWN \
    (BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER)
#if !BR_AUDIO_FUSION_FOUR_WAY_KIT
#error "the fixed job plans require four-way kit jobs"
#endif
#if BR_FX_GLOBAL_DELAY && !BR_AUDIO_FUSION_ONLY_BUILD
#error "global delay loans require joined fusion-only audio ownership"
#endif
#include "audio_fixed8_plan.h"
static volatile uint32_t br_audio_source_fx_fusion_active;
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
typedef struct {
    uint32_t sequence, epoch, frames, kit_part;
    uint32_t ready_queue_makespan, workclass_key;
    uint32_t role_desc[8];
    uint32_t independent_cost[7][2], finalizer_cost[2];
    uint8_t core_for_job[8], order_for_job[8], count_for_core[2];
    uint32_t solved_makespan;
} br_audio_foreground_fixed8_dto_t;
enum {
    BR_AUDIO_FOREGROUND_FIXED8_FREE = 0u,
    BR_AUDIO_FOREGROUND_FIXED8_INPUT = 1u,
    BR_AUDIO_FOREGROUND_FIXED8_SOLVING = 2u,
    BR_AUDIO_FOREGROUND_FIXED8_RESULT = 3u
};
static br_audio_foreground_fixed8_dto_t br_audio_foreground_fixed8_dto;
static volatile uint32_t br_audio_foreground_fixed8_state;
static volatile uint32_t br_audio_foreground_fixed8_epoch = 1u;
static uint32_t br_audio_foreground_fixed8_next_sequence;

void br_audio_fixed8_foreground_invalidate(void)
{
    uint32_t next = br_audio_foreground_fixed8_epoch + 1u;
    if (!next) next = 1u;
    RING_PUBLISH();
    br_audio_foreground_fixed8_epoch = next;
    RING_PUBLISH();
}
#endif

/* Worker jobs and their outputs must live in shared internal RAM rather than
 * CPU0's transient stack, so the resident CPU1 worker can safely dereference
 * the published job pointer. The audio ISR is the sole producer and joins all
 * jobs before returning, so one static workspace is sufficient. */
#ifdef BR_SPLIT_AUDIO
enum { BR_AUDIO_QUEUE_FAILED = 0u, BR_AUDIO_QUEUE_OK = 1u,
       BR_AUDIO_QUEUE_COMPLETE_LATE = 2u,
       BR_AUDIO_QUEUE_PUBLISHED_COMPLETE = 3u,
       BR_AUDIO_QUEUE_CUTOFF_DRAINED = 4u };
#if defined(FM1_DEVICE)
static br_audio_source_job_t br_audio_source_jobs[BR_AUDIO_MAX_SOURCE_JOBS]
    __attribute__((section(".pool"), aligned(4)));
#else
static br_audio_source_job_t br_audio_source_jobs[BR_AUDIO_MAX_SOURCE_JOBS];
#endif
static br_audio_source_queue_t br_audio_source_queue;
/* Split a synth track with heavy effects into a source job and an effects job,
 * so the two cores can balance stacked effects. The eight base jobs can gain
 * one tail per split track and one independent job for the shared returns. */
static uint32_t br_audio_graph_count_ok(uint32_t count)
{
    return count >= 8u && count <= 8u + (1 ? BR_SYNTH_PARTS + 1u : 0u);
}
/* The one job allowed to return after the deadline, all others complete: the kit
 * finalizer, a track effects tail or the shared returns. Nothing depends on
 * a terminal job. */
static uint32_t br_audio_late_index_ok(uint32_t index, uint32_t count);
/* Published before the matching worker submit; stable until both actors
 * relinquish the current frame. Unsupported render paths leave it clear. */
static volatile uint32_t br_audio_source_publication_enabled;
static uint32_t br_audio_source_can_publish_late(uint32_t n, uint32_t count)
{
#if BR_AUDIO_FUSION_ONLY_BUILD
    return BR_AUDIO_C1_LATE_OWNER_KNOWN &&
        BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
        BR_BLOCK == FM1_AUDIO_HALF_FRAMES && br_audio_graph_count_ok(count) &&
        br_audio_source_fx_fusion_active;
#else
    (void)n; (void)count;
    return 0u;
#endif
}
static br_audio_source_batch_t br_audio_legacy_batches[2];
static volatile uint32_t br_audio_source_legacy_mode = 1u;
typedef struct {
    uint32_t index;
    uint32_t returned_tick;
    uint32_t cutoff_tick;
} br_audio_source_late_t;
typedef struct {
    volatile uint32_t valid, index, returned_tick, cutoff_tick, deadline, sequence;
} br_audio_c1_late_record_t;
#define BR_AUDIO_C1_LATE_VALID 0x43314c54u
static br_audio_c1_late_record_t br_audio_c1_late_record;
/* Written only by the audio owner. Diagnostic readers exclude the audio IRQ. */
static volatile uint32_t br_audio_late_render;
static volatile uint32_t br_audio_late_drop_count;
static volatile uint32_t br_audio_partial_drop_count;
static volatile uint32_t br_audio_late_last_index, br_audio_late_last_count;
static volatile uint32_t br_audio_late_last_deadline, br_audio_late_last_return;
static volatile uint32_t br_audio_late_last_sequence;
static volatile uint32_t br_audio_late_last_cutoff;
static volatile uint32_t br_audio_late_last_core;

uint32_t br_engine_late_drop_get(void) { return br_audio_late_render; }
void br_audio_late_drop_snapshot(uint32_t out[9])
{
    if (!out) return;
    out[0] = br_audio_late_drop_count;
    out[1] = br_audio_late_last_index;
    out[2] = br_audio_late_last_count;
    out[3] = br_audio_late_last_deadline;
    out[4] = br_audio_late_last_return;
    out[5] = br_audio_late_last_sequence;
    out[6] = br_audio_late_last_cutoff;
    out[7] = br_audio_late_last_core;
    out[8] = br_audio_partial_drop_count;
}
void br_audio_late_drop_reset(void)
{
    br_audio_late_drop_count = 0u;
    br_audio_partial_drop_count = 0u;
    br_audio_late_last_index = br_audio_late_last_count = 0u;
    br_audio_late_last_deadline = br_audio_late_last_return = 0u;
    br_audio_late_last_sequence = 0u;
    br_audio_late_last_cutoff = 0u;
    br_audio_late_last_core = 0u;
}
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
/* CPU0-owned BSS only. The C1-shared job fields are copied here after a
 * confirmed hold/reset and before any output or engine state is cleared. */
static br_audio_failure_job_profile_t br_audio_failure_job_profile;

static uint32_t br_audio_failure_job_profile_fixed_plan_mode(void)
{
    uint32_t mode = 0u;
    mode |= BR_AUDIO_FAILURE_PLAN_FIXED_ENABLED;
    mode |= BR_AUDIO_FAILURE_PLAN_GENERAL_EIGHT;
    mode |= BR_AUDIO_FAILURE_PLAN_PART0_CPU0;
    mode |= BR_AUDIO_FAILURE_PLAN_FORCE_VALID_SIX;
    mode |= BR_AUDIO_FAILURE_PLAN_BALANCED_STARTUP;
    mode |= BR_AUDIO_FAILURE_PLAN_FAST_CUTOFF;
    if (br_audio_source_queue.fixed_plan_active)
        mode |= BR_AUDIO_FAILURE_PLAN_ACTIVE;
    return mode;
}

static uint32_t br_audio_failure_job_profile_read_sample(
    void *context, uint32_t index, br_audio_failure_job_sample_t *out)
{
    const br_audio_source_job_t *job;
    (void)context;
    if (!out || index >= br_audio_source_queue.count ||
        index >= BR_AUDIO_MAX_SOURCE_JOBS) return 0u;
    job = &br_audio_source_jobs[index];
    out->state = job->state;
    out->kind = job->kind;
    out->part = job->part;
    out->executor_core = job->executor_core;
    out->frames = job->frames;
    out->cost_hint = job->cost_hint;
    out->duration_ticks = job->duration_ticks;
    out->start_tick = job->failure_profile_start_tick;
    out->profile_flags = job->failure_profile_flags;
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    out->stage_flags = job->failure_profile_stage_flags;
    out->stage_start_tick = job->failure_profile_stage_start_tick;
    out->source_ticks = job->failure_profile_source_ticks;
    out->merge_ticks = job->failure_profile_merge_ticks;
    out->post_ticks = job->failure_profile_post_ticks;
    out->fx_ticks = job->failure_profile_fx_ticks;
#endif
    return 1u;
}

static __attribute__((noinline)) void br_audio_failure_job_profile_capture_after_reset(
    uint32_t reset_confirmed, uint32_t reset_request_tick,
    uint32_t queue_origin_tick, uint32_t frames,
    uint32_t origin_estimated, uint32_t queue_source_start_tick,
    uint32_t source_start_estimated)
{
    uint32_t uncontained = br_engine_pipeline_uncontained_fault_get();
    if (!reset_confirmed || uncontained) return;
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#endif
    (void)br_audio_failure_job_profile_capture(
        &br_audio_failure_job_profile, reset_confirmed, uncontained,
        frames,
        br_audio_source_queue.count,
        br_audio_source_queue.completed,
        br_audio_failure_job_profile_fixed_plan_mode(),
        queue_origin_tick, queue_source_start_tick,
        br_audio_source_queue.deadline_tick, reset_request_tick,
        origin_estimated, source_start_estimated,
        br_audio_failure_job_profile_read_sample, 0);
}

uint32_t br_audio_failure_job_profile_read_page(
    uint32_t page, uint32_t words[BR_AUDIO_FAILURE_JOB_PROFILE_PAGE_WORDS])
{
    return br_audio_failure_job_profile_encode_requested_page(
        &br_audio_failure_job_profile, page, words);
}
#endif
/* track source, postprocess, and track FX can share one
 * bounded queue job. */
static volatile uint32_t br_audio_source_fx_fusion;
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
typedef struct {
    uint32_t average_ticks[2];
    uint32_t samples[2];
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
    uint32_t peak_ticks[2];
#endif
    uint32_t last_core;
    uint32_t has_last_core;
    uint32_t signature;
} br_audio_fusion_job_history_t;
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
#define BR_AUDIO_FUSION_HISTORY_SLOTS 5u
#else
#define BR_AUDIO_FUSION_HISTORY_SLOTS 4u
#endif
#if defined(FM1_DEVICE)
static br_audio_fusion_job_history_t br_audio_fusion_job_history[
    BR_PARTS][BR_AUDIO_FUSION_HISTORY_SLOTS][2]
    __attribute__((section(".pool"), aligned(4)));
#else
static br_audio_fusion_job_history_t br_audio_fusion_job_history[
    BR_PARTS][BR_AUDIO_FUSION_HISTORY_SLOTS][2];
#endif
#if BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE || \
    BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE || \
    BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE || \
    BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE
/* A voice signature can include pending/override lane state, which workers
 * consume during rendering. Keep the pre-dispatch key for history commit.
 * Zero means no snapshot. Valid job signatures map a zero hash to one. */
static uint32_t br_audio_fusion_signature_snapshot[
    BR_AUDIO_MAX_SOURCE_JOBS];
#endif
#endif
#if !BR_AUDIO_FUSION_JOB_TIMING_DIAG
static uint32_t br_audio_job_timing_now(void)
{
#if defined(FM1_DEVICE)
    return fm1_ticks();
#elif defined(BR_SOURCE_QUEUE_TEST)
    extern uint32_t br_audio_source_test_ticks(void);
    return br_audio_source_test_ticks();
#else
    return 0u;
#endif
}

static uint32_t br_audio_job_timing_core(void)
{
#if defined(FM1_DEVICE)
    uint32_t core = fm1_fault_diag_read_cpu_id();
#elif defined(BR_SOURCE_QUEUE_TEST)
    extern __thread uint32_t test_core_id;
    uint32_t core = test_core_id;
#else
    uint32_t core = 0u;
#endif
    return core < 2u ? core : 0u;
}
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
static volatile uint32_t br_audio_job_timing_collect;
static volatile uint32_t br_audio_job_timing_frames;
static volatile uint32_t br_audio_job_timing_expected_jobs;
static volatile uint32_t br_audio_job_timing_queue_start;
static volatile uint32_t br_audio_job_timing_core_ticks[2];
static volatile uint32_t br_audio_job_timing_core_jobs[2];
static volatile uint32_t br_audio_job_timing_kind_ticks[2][BR_AUDIO_JOB_KIND_COUNT];
static volatile uint32_t br_audio_job_timing_kind_jobs[2][BR_AUDIO_JOB_KIND_COUNT];
static volatile uint32_t br_audio_job_timing_part_ticks[2][BR_PARTS];
static volatile uint32_t br_audio_job_timing_part_jobs[2][BR_PARTS];
static volatile uint32_t br_audio_job_timing_sealed_seq;
static volatile br_audio_source_job_timing_t br_audio_job_timing_sealed;
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
static volatile uint32_t br_audio_stage_source_ticks[2][BR_PARTS];
static volatile uint32_t br_audio_stage_fx_ticks[2][BR_PARTS];
static volatile uint32_t br_audio_stage_source_jobs[2][BR_PARTS];
static volatile uint32_t br_audio_stage_fx_jobs[2][BR_PARTS];
static volatile br_audio_source_stage_timing_t br_audio_stage_timing_sealed;
#endif
static uint32_t br_audio_job_timing_generation;

typedef char br_audio_job_timing_words_match[
    (sizeof(br_audio_source_job_timing_t) / sizeof(uint32_t) ==
     BR_AUDIO_SOURCE_JOB_TIMING_WORDS) ? 1 : -1];
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
typedef char br_audio_stage_timing_words_match[
    (sizeof(br_audio_source_stage_timing_t) / sizeof(uint32_t) ==
     BR_AUDIO_SOURCE_STAGE_TIMING_WORDS) ? 1 : -1];
#endif

static uint32_t br_audio_job_timing_now(void)
{
#if defined(FM1_DEVICE)
    return fm1_ticks();
#elif defined(BR_SOURCE_QUEUE_TEST)
    extern uint32_t br_audio_source_test_ticks(void);
    return br_audio_source_test_ticks();
#else
    return 0u;
#endif
}

static uint32_t br_audio_job_timing_core(void)
{
#if defined(FM1_DEVICE)
    uint32_t core = fm1_fault_diag_read_cpu_id();
#elif defined(BR_SOURCE_QUEUE_TEST)
    extern __thread uint32_t test_core_id;
    uint32_t core = test_core_id;
#else
    uint32_t core = 0u;
#endif
    return core < 2u ? core : 0u;
}

static void br_audio_job_timing_job_end_at(br_audio_source_job_t *job,
                                          uint32_t core, uint32_t started,
                                          uint32_t ended)
{
    uint32_t elapsed;
    if (!br_audio_job_timing_collect || !job || core >= 2u ||
        job->kind >= BR_AUDIO_JOB_KIND_LIMIT || job->part >= BR_PARTS) return;
    elapsed = ended - started;
    job->duration_ticks = elapsed;
    job->executor_core = core;
    br_audio_job_timing_core_ticks[core] += elapsed;
    br_audio_job_timing_core_jobs[core] += 1u;
    /* The wire kind breakdown has only three slots, but all six graph kinds
     * must update scheduler history inputs and core/part totals. */
    if (job->kind < BR_AUDIO_JOB_KIND_COUNT) {
        br_audio_job_timing_kind_ticks[core][job->kind] += elapsed;
        br_audio_job_timing_kind_jobs[core][job->kind] += 1u;
    }
    br_audio_job_timing_part_ticks[core][job->part] += elapsed;
    br_audio_job_timing_part_jobs[core][job->part] += 1u;
}

static void br_audio_job_timing_job_end(br_audio_source_job_t *job,
                                       uint32_t core, uint32_t started)
{
    br_audio_job_timing_job_end_at(job, core, started,
                                   br_audio_job_timing_now());
}


#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
static void br_audio_job_timing_stage_end(uint32_t part, uint32_t core,
                                         uint32_t started, uint32_t fx_stage)
{
    uint32_t elapsed;
    if (!br_audio_job_timing_collect || core >= 2u || part >= BR_PARTS) return;
    elapsed = br_audio_job_timing_now() - started;
    if (fx_stage) {
        br_audio_stage_fx_ticks[core][part] += elapsed;
        if (br_audio_stage_fx_jobs[core][part] < 15u)
            br_audio_stage_fx_jobs[core][part] += 1u;
    } else {
        br_audio_stage_source_ticks[core][part] += elapsed;
        if (br_audio_stage_source_jobs[core][part] < 15u)
            br_audio_stage_source_jobs[core][part] += 1u;
    }
}
#endif

static void br_audio_job_timing_begin(uint32_t frames, uint32_t jobs)
{
    uint32_t core, index;
    br_audio_job_timing_collect = 0u;
    br_audio_job_timing_frames = frames;
    br_audio_job_timing_expected_jobs = jobs;
    br_audio_job_timing_core_ticks[0] = br_audio_job_timing_core_ticks[1] = 0u;
    br_audio_job_timing_core_jobs[0] = br_audio_job_timing_core_jobs[1] = 0u;
    for (core = 0u; core < 2u; ++core) {
        for (index = 0u; index < BR_AUDIO_JOB_KIND_COUNT; ++index) {
            br_audio_job_timing_kind_ticks[core][index] = 0u;
            br_audio_job_timing_kind_jobs[core][index] = 0u;
        }
        for (index = 0u; index < BR_PARTS; ++index) {
            br_audio_job_timing_part_ticks[core][index] = 0u;
            br_audio_job_timing_part_jobs[core][index] = 0u;
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
            br_audio_stage_source_ticks[core][index] = 0u;
            br_audio_stage_fx_ticks[core][index] = 0u;
            br_audio_stage_source_jobs[core][index] = 0u;
            br_audio_stage_fx_jobs[core][index] = 0u;
#endif
        }
    }
    br_audio_job_timing_queue_start = br_audio_job_timing_now();
    br_audio_job_timing_collect = 1u;
}

static void br_audio_job_timing_seal(uint32_t completed)
{
    uint32_t core, index, seq, wall_ticks;
    if (!br_audio_job_timing_collect ||
        completed != br_audio_job_timing_expected_jobs ||
        br_audio_job_timing_core_jobs[0] + br_audio_job_timing_core_jobs[1] != completed)
        return;
    wall_ticks = br_audio_job_timing_now() - br_audio_job_timing_queue_start;
#if BR_AUDIO_FUSION_PEAK_JOB_TIMING_DIAG
    /* Keep one coherent, fully joined queue: every field in the record below
     * belongs to the frame that set this peak. No cross-frame arithmetic. */
    if (br_audio_job_timing_sealed.valid &&
        wall_ticks <= br_audio_job_timing_sealed.queue_wall_ticks) {
        br_audio_job_timing_collect = 0u;
        return;
    }
#endif
    /* Queue workers have all joined before this function. The sequence lets a
     * foreground diagnostic copy the old sealed record if an audio interrupt
     * arrives partway through publication. */
    seq = br_audio_job_timing_sealed_seq;
    if (seq & 1u) ++seq;
    br_audio_job_timing_sealed_seq = seq + 1u;
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
    br_audio_job_timing_sealed.version = 1u;
    br_audio_job_timing_sealed.generation = ++br_audio_job_timing_generation;
    br_audio_job_timing_sealed.valid = 1u;
    br_audio_job_timing_sealed.frames = br_audio_job_timing_frames;
    br_audio_job_timing_sealed.job_count = br_audio_job_timing_expected_jobs;
    br_audio_job_timing_sealed.completed = completed;
    br_audio_job_timing_sealed.queue_wall_ticks = wall_ticks;
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
    br_audio_stage_timing_sealed.version = 1u;
    br_audio_stage_timing_sealed.generation =
        br_audio_job_timing_sealed.generation;
    br_audio_stage_timing_sealed.valid = 1u;
    br_audio_stage_timing_sealed.frames = br_audio_job_timing_frames;
    br_audio_stage_timing_sealed.job_count =
        br_audio_job_timing_expected_jobs;
    br_audio_stage_timing_sealed.completed = completed;
    br_audio_stage_timing_sealed.queue_wall_ticks = wall_ticks;
    br_audio_stage_timing_sealed.core_mask = 0u;
#endif
    for (core = 0u; core < 2u; ++core) {
        br_audio_job_timing_sealed.core_ticks[core] =
            br_audio_job_timing_core_ticks[core];
        br_audio_job_timing_sealed.core_jobs[core] =
            br_audio_job_timing_core_jobs[core];
        for (index = 0u; index < BR_AUDIO_JOB_KIND_COUNT; ++index) {
            br_audio_job_timing_sealed.kind_ticks[core][index] =
                br_audio_job_timing_kind_ticks[core][index];
            br_audio_job_timing_sealed.kind_jobs[core][index] =
                br_audio_job_timing_kind_jobs[core][index];
        }
        for (index = 0u; index < BR_PARTS; ++index) {
            br_audio_job_timing_sealed.part_ticks[core][index] =
                br_audio_job_timing_part_ticks[core][index];
            br_audio_job_timing_sealed.part_jobs[core][index] =
                br_audio_job_timing_part_jobs[core][index];
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
            uint32_t source_jobs = br_audio_stage_source_jobs[core][index];
            uint32_t fx_jobs = br_audio_stage_fx_jobs[core][index];
            br_audio_stage_timing_sealed.source_ticks[core][index] =
                br_audio_stage_source_ticks[core][index];
            br_audio_stage_timing_sealed.fx_ticks[core][index] =
                br_audio_stage_fx_ticks[core][index];
            br_audio_stage_timing_sealed.packed_jobs[core][index] =
                (source_jobs & 15u) | ((fx_jobs & 15u) << 4);
            if (source_jobs || fx_jobs)
                br_audio_stage_timing_sealed.core_mask |= 1u << core;
#endif
        }
    }
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
    br_audio_job_timing_sealed_seq = seq + 2u;
    br_audio_job_timing_collect = 0u;
}

static uint32_t br_audio_source_job_timing_snapshot_try(
    br_audio_source_job_timing_t *out)
{
    uint32_t before, after;
    if (!out) return 0u;
    before = br_audio_job_timing_sealed_seq;
    if (before & 1u) return 0u;
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
    out->version = br_audio_job_timing_sealed.version;
        out->generation = br_audio_job_timing_sealed.generation;
        out->valid = br_audio_job_timing_sealed.valid;
        out->frames = br_audio_job_timing_sealed.frames;
        out->job_count = br_audio_job_timing_sealed.job_count;
        out->completed = br_audio_job_timing_sealed.completed;
        out->queue_wall_ticks = br_audio_job_timing_sealed.queue_wall_ticks;
        for (uint32_t core = 0u; core < 2u; ++core) {
            out->core_ticks[core] = br_audio_job_timing_sealed.core_ticks[core];
            out->core_jobs[core] = br_audio_job_timing_sealed.core_jobs[core];
            for (uint32_t index = 0u; index < BR_AUDIO_JOB_KIND_COUNT; ++index) {
                out->kind_ticks[core][index] =
                    br_audio_job_timing_sealed.kind_ticks[core][index];
                out->kind_jobs[core][index] =
                    br_audio_job_timing_sealed.kind_jobs[core][index];
            }
            for (uint32_t index = 0u; index < BR_PARTS; ++index) {
                out->part_ticks[core][index] =
                    br_audio_job_timing_sealed.part_ticks[core][index];
                out->part_jobs[core][index] =
                    br_audio_job_timing_sealed.part_jobs[core][index];
            }
        }
#if defined(FM1_DEVICE)
        fm1_memory_publish_sync();
#else
        __sync_synchronize();
#endif
    after = br_audio_job_timing_sealed_seq;
    return before == after && !(after & 1u);
}

void br_audio_source_job_timing_snapshot(br_audio_source_job_timing_t *out)
{
    while (out && !br_audio_source_job_timing_snapshot_try(out)) { }
}


void br_audio_source_stage_timing_snapshot(
    br_audio_source_stage_timing_t *out)
{
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
    uint32_t before, after;
    if (!out) return;
    for (;;) {
        before = br_audio_job_timing_sealed_seq;
        if (before & 1u) continue;
#if defined(FM1_DEVICE)
        fm1_memory_publish_sync();
#else
        __sync_synchronize();
#endif
        out->version = br_audio_stage_timing_sealed.version;
        out->generation = br_audio_stage_timing_sealed.generation;
        out->valid = br_audio_stage_timing_sealed.valid;
        out->frames = br_audio_stage_timing_sealed.frames;
        out->job_count = br_audio_stage_timing_sealed.job_count;
        out->completed = br_audio_stage_timing_sealed.completed;
        out->queue_wall_ticks = br_audio_stage_timing_sealed.queue_wall_ticks;
        out->core_mask = br_audio_stage_timing_sealed.core_mask;
        for (uint32_t core = 0u; core < 2u; ++core) {
            for (uint32_t part = 0u; part < BR_PARTS; ++part) {
                out->source_ticks[core][part] =
                    br_audio_stage_timing_sealed.source_ticks[core][part];
                out->fx_ticks[core][part] =
                    br_audio_stage_timing_sealed.fx_ticks[core][part];
                out->packed_jobs[core][part] =
                    br_audio_stage_timing_sealed.packed_jobs[core][part];
            }
        }
#if defined(FM1_DEVICE)
        fm1_memory_publish_sync();
#else
        __sync_synchronize();
#endif
        after = br_audio_job_timing_sealed_seq;
        if (before == after && !(after & 1u)) break;
    }
#else
    if (out) *out = (br_audio_source_stage_timing_t){0};
#endif
}

void br_audio_source_job_timing_reset(void)
{
    uint32_t seq;
    br_audio_job_timing_collect = 0u;
    seq = br_audio_job_timing_sealed_seq;
    if (seq & 1u) ++seq;
    br_audio_job_timing_sealed_seq = seq + 1u;
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
    br_audio_job_timing_sealed = (br_audio_source_job_timing_t){0};
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
    br_audio_stage_timing_sealed = (br_audio_source_stage_timing_t){0};
#endif
    br_audio_job_timing_generation = 0u;
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
    br_audio_job_timing_sealed_seq = seq + 2u;
}
#else
void br_audio_source_job_timing_snapshot(br_audio_source_job_timing_t *out)
{
    if (out) *out = (br_audio_source_job_timing_t){0};
}
void br_audio_source_stage_timing_snapshot(
    br_audio_source_stage_timing_t *out)
{
    if (out) *out = (br_audio_source_stage_timing_t){0};
}
void br_audio_source_job_timing_reset(void) { }
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
/* Only the profiling diagnostic build needs this cross-core indication. It is
 * published before worker submission and cleared only after a safe join. */
static volatile uint32_t br_audio_runtime_trace_chunk_active;
#endif
#if defined(BR_SOURCE_BATCH_TEST) && !defined(FM1_DEVICE)
/* Cost injection exists only in the focused host test translation unit. */
static uint32_t br_audio_source_batch_test_cost[BR_PARTS][BR_AUDIO_KIT_JOB_LANES];
#endif
#if defined(BR_SOURCE_QUEUE_TEST)
extern uint32_t br_audio_source_test_parallel;
extern uint32_t br_audio_source_test_start(void *queue);
extern uint32_t br_audio_source_test_join(void);
extern uint32_t br_audio_source_test_join_ticks(uint32_t timeout_ticks);
extern void br_audio_source_test_begin(uint32_t job_index);
extern void br_audio_source_test_end(uint32_t job_index);
extern void br_audio_source_test_reset(uint32_t job_count);
extern uint32_t br_audio_source_test_done(uint32_t job_count);
#endif

uint32_t br_engine_source_mode_get(void) { return br_audio_source_legacy_mode; }
void br_engine_source_mode_set(uint32_t mode) { if (mode <= 1u) br_audio_source_legacy_mode = mode; }
uint32_t br_engine_source_fx_fusion_get(void) { return br_audio_source_fx_fusion; }
void br_engine_source_fx_fusion_set(uint32_t enabled)
{
    const uint32_t value = enabled ? 1u : 0u;
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    if (br_audio_source_fx_fusion != value)
        br_audio_fixed8_foreground_invalidate();
#endif
    br_audio_source_fx_fusion = value;
}
/* FX fusion entrypoints reside in the target's RAM audio section. Keep these
 * cross-section calls indirect so XIP callers do not require long-jump stubs. */
static uint32_t br_audio_call_fx_fusion_prepare(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    uint32_t (* volatile call)(int32_t (*)[BR_BLOCK], uint32_t) =
        br_fx_fusion_prepare;
    return call(bus, n);
}
static void br_audio_call_fx_fusion_process_track(
    uint32_t part, const int32_t *input, uint32_t n
    )
{
    void (* volatile call)(uint32_t, const int32_t *, uint32_t) =
        br_fx_fusion_process_track;
    call(part, input, n);
}
static uint32_t br_audio_call_fx_shared_reverb_runs(void)
{
    uint32_t (* volatile call)(void) = br_fx_shared_reverb_runs;
    return call();
}
static void br_audio_call_fx_shared_reverb_separate(void)
{
    void (* volatile call)(void) = br_fx_shared_reverb_separate;
    call();
}
static void br_audio_call_fx_shared_reverb(uint32_t n)
{
    void (* volatile call)(uint32_t) = br_fx_fusion_shared_reverb;
    call(n);
}
static uint32_t br_audio_call_fx_shared_reverb_cost(void)
{
    uint32_t (* volatile call)(void) = br_fx_shared_reverb_cost;
    return call();
}
#if defined(BR_FX_GLOBAL_DELAY) && BR_FX_GLOBAL_DELAY
static uint32_t br_audio_call_fx_shared_delay_runs(void)
{
    uint32_t (* volatile call)(void) = br_fx_shared_delay_runs;
    return call();
}
static void br_audio_call_fx_shared_delay_separate(void)
{
    void (* volatile call)(void) = br_fx_fusion_shared_delay_separate;
    call();
}
static void br_audio_call_fx_shared_delay(uint32_t n)
{
    void (* volatile call)(uint32_t) = br_fx_fusion_shared_delay;
    call(n);
}
static uint32_t br_audio_call_fx_shared_delay_cost(void)
{
    uint32_t (* volatile call)(void) = br_fx_shared_delay_cost;
    return call();
}
#endif
static uint32_t br_audio_shared_fx_runs(void)
{
#if BR_FX_GLOBAL_DELAY
    if (br_audio_call_fx_shared_delay_runs()) return 1u;
#endif
    return br_audio_call_fx_shared_reverb_runs();
}
static void br_audio_call_fx_fusion_cancel(void)
{
    void (* volatile call)(void) = br_fx_fusion_cancel;
    call();
}
static uint32_t br_audio_call_fx_fusion_complete(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    uint32_t (* volatile call)(int32_t (*)[BR_BLOCK], uint32_t) =
        br_fx_fusion_complete;
    return call(bus, n);
}
static uint32_t br_audio_call_fx_fusion_matches_mask(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t mask)
{
    uint32_t (* volatile call)(int32_t (*)[BR_BLOCK], uint32_t, uint32_t) =
        br_fx_fusion_matches_mask;
    return call(bus, n, mask);
}
static uint32_t br_audio_call_fx_fusion_cost(uint32_t part)
{
    uint32_t (* volatile call)(uint32_t) = br_fx_fusion_cost;
    return call(part);
}
static void br_audio_source_fusion_cancel(void)
{
    if (br_audio_source_fx_fusion_active) {
        br_audio_call_fx_fusion_cancel();
        br_audio_source_fx_fusion_active = 0u;
    }
}
#endif
/* Track-role validation guarantees there is exactly one kit. Partial lane
 * buses therefore need one owner rather than four impossible kit instances. */
_Static_assert(BR_DRUM_PART == 3u && BR_PARTS == 4u && BR_DRUM_LANES == 4u,
               "single-kit partial storage depends on fixed track roles");
#if defined(FM1_DEVICE)
static int32_t br_audio_kit_partial[1][BR_AUDIO_KIT_JOB_LANES][BR_BLOCK]
    __attribute__((section(".pool"), aligned(4)));
#else
static int32_t br_audio_kit_partial[1][BR_AUDIO_KIT_JOB_LANES][BR_BLOCK];
#endif
#if BR_KIT_KEY_ROWS
#if defined(FM1_DEVICE)
__attribute__((section(".pool"), aligned(4)))
#endif
static int32_t br_audio_kit_key_partial[BR_KIT_KEY_ROWS][BR_BLOCK];
#endif
/* CPU0 audio IRQ is the only peak writer; CPU0 foreground is the only reader
 * and enable writer. CPU1 does not touch this mailbox. Aligned word accesses
 * cannot tear on the target; compiler barriers preserve publication order across
 * an IRQ. This is target-specific ISR/foreground synchronization. */
static volatile uint32_t br_kit_meter_enabled __attribute__((aligned(4)));
static volatile uint32_t br_kit_meter_values[BR_DRUM_LANES] __attribute__((aligned(4)));
static volatile uint32_t br_kit_meter_epoch __attribute__((aligned(4)));
BR_AUDIO_API void br_audio_kit_meter_enable(uint32_t enabled)
{
    RING_PUBLISH();
    br_kit_meter_enabled = !!enabled;
    RING_PUBLISH();
}
BR_AUDIO_API uint32_t br_audio_kit_meter_read(uint32_t lane)
{
    uint32_t value = lane < BR_DRUM_LANES ? br_kit_meter_values[lane] : 0u;
    RING_PUBLISH();
    return value;
}
BR_AUDIO_API uint32_t br_audio_kit_meter_epoch(void)
{
    uint32_t epoch = br_kit_meter_epoch;
    RING_PUBLISH();
    return epoch;
}
BR_POLY_COLD static void br_audio_kit_meter_capture(uint32_t n, uint32_t mode)
{
    static uint32_t was_enabled;
    uint32_t lane;
    RING_PUBLISH();
    if (!br_kit_meter_enabled) {
        was_enabled = 0u;
        return;
    }
    for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
        uint32_t peak = 0u;
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        if (mode == 1u || mode == 4u) {
            uint32_t i;
            for (i = 0u; i < n; ++i) {
                int32_t value = br_audio_kit_partial[0][lane][i];
                uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
                if (magnitude > peak) peak = magnitude;
            }
            if (peak > 32768u) peak = 32768u;
        }
#endif
        {
            uint32_t prev = was_enabled ? br_kit_meter_values[lane] : 0u;
            uint32_t fall = prev > 8u ? prev - (prev >> 3) : 0u;
            br_kit_meter_values[lane] = peak > fall ? peak : fall;
        }
    }
    was_enabled = 1u;
    RING_PUBLISH();
    ++br_kit_meter_epoch;
    RING_PUBLISH();
}
#if defined(__ELF__) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static int32_t br_audio_fused_osc_block[BR_PARTS] __attribute__((section(".pool")));
#else
static int32_t br_audio_fused_osc_block[BR_PARTS];
#endif

typedef union {
    uint64_t align;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    uint8_t plaits[PLAITS_STATE_BYTES];
    uint8_t plaits_kit[PLAITS_KIT_STATE_BYTES];
    uint8_t plaits_kit_pair[2u * PLAITS_KIT_STATE_BYTES];
    uint8_t plaits_kit_quad[4u * PLAITS_KIT_STATE_BYTES];
#endif
} br_dsp_state_t;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
typedef char br_dsp_state_cap[(sizeof(br_dsp_state_t) <= PLAITS_STATE_BYTES) ? 1 : -1];
typedef char br_dsp_state_stride_alignment[(sizeof(br_dsp_state_t) % PLAITS_STATE_ALIGN == 0u) ? 1 : -1];
#endif

typedef struct {
    uint32_t stage, note, velocity;
    uint32_t level;
    uint32_t attack, decay, release;
    uint32_t attack_step, decay_step, release_step;
    uint32_t sustain, amp, release_start, release_step_start;
    uint32_t pos, decay_target;          /* Q16 level (attack) or Q31 x (decay/release, level x^2) */
    uint32_t velocity_gain_q15, velocity_gain_target_q15;
    uint32_t velocity_gain_ramp_left;
    uint32_t lpg_gate_remaining;
    int32_t velocity_gain_step;
} br_env_t;

#define BR_ENV_VELOCITY_RAMP_SAMPLES 32u
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
/* A released note of a BR_PLAITS_GATE_FOLLOWS_ENV model whose Plaits gate is still up (dropped when the amp
 * envelope is off). Written by the note handlers, read and cleared by the track's render between them. */
static uint8_t br_plaits_gate_hold[BR_PARTS];
#endif

#if defined(__ELF__)
static br_dsp_state_t br_dsp[BR_PARTS] __attribute__((section(".pool"), aligned(8)));
#else
static br_dsp_state_t br_dsp[BR_PARTS];
#endif
static br_sound_t br_cached_sound[BR_PARTS];
static br_mod_config_t br_cached_mod[BR_PARTS];
static br_fx_config_t br_cached_fx[BR_PARTS];
static br_sound_t br_effective_sound[BR_PARTS];
static br_fx_config_t br_effective_fx[BR_PARTS];
static int32_t br_pitch_mod_q7[BR_PARTS];
static uint32_t br_cached_lane[BR_PARTS][BR_DRUM_LANES];
#if defined(__ELF__) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static br_kit_source_controls_t br_audio_kit_source_controls[BR_PARTS]
    __attribute__((section(".pool")));
#else
static br_kit_source_controls_t br_audio_kit_source_controls[BR_PARTS];
#endif
static uint32_t br_cached_revision[BR_PARTS];
static uint8_t br_cached_mod_inactive[BR_PARTS];
static uint8_t br_effective_valid[BR_PARTS];
/* The track LEVEL (after modulation) each rebuild produced: the level slew
 * replaces br_effective_sound[p].level with the law value, so it keeps the knob here. */
static uint8_t br_level_raw[BR_PARTS];
static uint8_t br_mode[BR_PARTS];           /* 3 Plaits mono, 4 Plaits kit; 0 off; 1 (Braids and sample kits) and 2 retired. */
static uint8_t br_active_preset[BR_PARTS];
/* The engine a new note of a synth track starts on: the track's, as MODEL modulation has it in this block.
 * A note keeps the engine it started on (owner, 8 Dec 2026): the track's own voice takes this one when its
 * next note starts or while it sounds nothing (br_model_mono_limit), a chord voice in its start block
 * (br_chord_voice_mix). Without MODEL modulation it is the track's engine. */
static uint8_t br_model_next[BR_SYNTH_PARTS] = {255u, 255u, 255u};
/* The track's own voice started a note in this block before br_model_mono_limit (br_start_note_now: the
 * block's events, deferred starts and the sequencer). Cleared at the top of each block (br_engine_render),
 * so a note started later in a block (a played note the audit hands back to the own voice) is not taken for
 * a start in the next: it keeps the engine it was struck on. */
static uint8_t br_model_note[BR_SYNTH_PARTS];
static br_env_t br_env[BR_PARTS];
#if BR_MODEL_MOD
#if !FM1_PLAITS_PREWARM_MODEL
#error "MODEL modulation experiment requires Plaits model preparation"
#endif
/* MODEL modulation moves a track's engine, and an engine that is switched under a sounding note starts with
 * nothing sounding: the struck ones (STRING, MODAL, the drums) stay silent until a note strikes them. So a
 * note keeps the engine it started on. The track's own voice takes the modulated engine in the block its
 * next note starts in, or while it sounds nothing; until then br_effective_sound[p].preset is held at the
 * engine it plays. One track's voice changes in a block (a switch is a cold start's work); another whose
 * turn it is not keeps its engine for this note and takes the change at its next. A sound replaced by
 * hand is taken at once, as before. This is a work scheduling bound, not a proof that one cold start meets
 * the target deadline. */
static uint8_t br_model_mono_base[BR_SYNTH_PARTS] = {255u, 255u, 255u};
static uint8_t br_model_mono_applied[BR_SYNTH_PARTS] = {255u, 255u, 255u};
static uint8_t br_model_mono_cursor;
BR_POLY_COLD static void br_model_mono_limit(void)
{
    uint32_t turn, p, admitted = 0u, start = br_model_mono_cursor;
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) {
        uint32_t base = br_cached_sound[p].preset;
        if (!br_is_plaits(base)) { br_model_mono_base[p] = br_model_mono_applied[p] = br_model_next[p] = 255u; continue; }
        if (br_model_mono_base[p] != base)
            br_model_mono_base[p] = br_model_mono_applied[p] = (uint8_t)base;
        br_model_next[p] = (uint8_t)(br_is_plaits(br_effective_sound[p].preset) ? br_effective_sound[p].preset : base);
    }
    for (turn = 0u; turn < BR_SYNTH_PARTS; ++turn) {
        p = (start + turn) % BR_SYNTH_PARTS;
        if (br_model_mono_applied[p] == 255u || !br_is_plaits(br_effective_sound[p].preset)) continue;
        if (br_effective_sound[p].preset != br_model_mono_applied[p]) {
            if (!admitted && (br_model_note[p] || br_env[p].stage == BR_ENV_OFF)) {
                br_model_mono_applied[p] = (uint8_t)br_effective_sound[p].preset;
                br_model_mono_cursor = (uint8_t)((p + 1u) % BR_SYNTH_PARTS);
                admitted = 1u;
            } else {
                br_effective_sound[p].preset = br_model_mono_applied[p];
                br_effective_valid[p] = 0u; /* retry even after modulation turns off */
            }
        }
    }
}
#endif
/* The engine (preset) the track's own voice plays. With MODEL modulation it is the one its note started on,
 * which br_effective_sound[p].preset holds only from br_model_mono_limit to the end of the block: before
 * it, while the block's events are taken, that field has the modulated engine. */
static uint32_t br_voice_preset(uint32_t p)
{
#if BR_MODEL_MOD
    if (p < BR_SYNTH_PARTS && br_model_mono_applied[p] != 255u) return br_model_mono_applied[p];
#endif
    return br_effective_sound[p].preset;
}
static br_glide_t br_mono_glide[BR_SYNTH_PARTS];
static int32_t br_mono_lpg[BR_SYNTH_PARTS];
static br_filter_t br_filter[BR_PARTS];
static br_mod_state_t br_mod_state[BR_PARTS];
/* One free-running oscillator supplies the same signal to every track. */
static br_mod_state_t br_global_lfo_state = {.held = {16384}, .rng = 0x474c464fu};
/* Song block state (pattern_arranger.c). The foreground keeps br_song_next at the state of the bar
 * that starts at the next bar line; audio takes it there, in the block that would also swap the
 * pattern (br_song_latch), or at once when br_song_take is set (song start, an edit of the playing
 * block, leaving the song). Word: bits 0..6 mutes (tracks, then drum lanes), bit 7 fill,
 * bits 8..14 SONG A, bits 16..22 SONG B, bit 31 the song ends at this bar line: audio stops the
 * transport there itself, before the pattern's first step can sound again (the foreground's own
 * stop comes some milliseconds later, after that step has fired). */
volatile uint32_t br_song_next, br_song_live, br_song_take, br_song_ahead;
volatile uint8_t br_song_wait, br_song_midi;
static volatile uint32_t br_pattern_host_wait;   /* blocks a queued swap has waited for the foreground */
static int32_t br_song_value[2];       /* SONG A and B as sources, 0..32767, slewed each block */
static void br_song_advance(void)
{
    uint32_t live = br_song_live;
    for (uint32_t i = 0u; i < 2u; ++i) {
        int32_t target = (int32_t)(((live >> (8u + 8u * i)) & 127u) * 32767u / 127u);
        int32_t step = (target - br_song_value[i]) / 8;
        br_song_value[i] = step ? br_song_value[i] + step : target;
    }
}
static uint32_t br_tempo_quarter_frames(void);
static uint32_t br_metro_frames;
/* The global LFO's sync: 0 free, 1..16 a division (index + 1). Not saved yet. */
volatile uint8_t br_global_lfo_sync_div;
static uint32_t br_sync_bar, br_sync_last;
static uint8_t br_sync_was_playing;
static void br_sync_advance(uint32_t n)
{
    uint32_t quarter = br_tempo_quarter_frames();
    if (!quarter) return;
    if (br_playing) {
        uint32_t at = (br_global_beat & 3u) * quarter + br_metro_frames;   /* frames into the bar */
        if (!br_sync_was_playing) br_sync_bar = 0u;
        else if (at < br_sync_last) ++br_sync_bar;
        br_sync_last = at;
        at *= 4u;                                                           /* sixteenths * quarter */
        br_sync_pos_q16 = ((br_sync_bar * 16u + at / quarter) << 16) + ((at % quarter) << 16) / quarter;
    } else br_sync_pos_q16 += (n << 18) / quarter;
    br_sync_was_playing = (uint8_t)br_playing;
}
/* The distribution FM-1 keeps frequently visited block controls in RAM.
 * The master range and BIT kernel take their place in flash. Calls across
 * the two regions need absolute targets on pi32v2. */
#if BR_CONTROL_RAM
#define BR_CONTROL_CODE __attribute__((section(".ram_audio.fx"), noinline))
#define BR_CONTROL_CALL(fn, ...) \
    ({ __typeof__(&(fn)) volatile control_fn_ = &(fn); control_fn_(__VA_ARGS__); })
#else
#define BR_CONTROL_CODE
#define BR_CONTROL_CALL(fn, ...) fn(__VA_ARGS__)
#endif
static BR_CONTROL_CODE void br_global_lfo_advance(uint32_t n)
{
    uint32_t old = br_global_lfo_state.phase[0];
    br_song_advance();
    br_sync_advance(n);
    if (br_global_lfo_sync_div) br_global_lfo_state.phase[0] = br_sync_phase(br_global_lfo_sync_div - 1u);
    else
    br_global_lfo_state.phase[0] += br_mod_lfo_delta(br_mod_clamp_u7(br_master.global_lfo.rate) * 256u, n);
    if (br_global_lfo_state.phase[0] < old && br_master.global_lfo.wave == BR_WAVE_RANDOM)
        br_global_lfo_state.held[0] = (int32_t)(br_mod_rng(&br_global_lfo_state.rng) >> 16) - 32768;
}
static int32_t br_global_lfo_signal(void)
{
    uint32_t wave = br_master.global_lfo.wave;
    return br_mod_lfo(&br_global_lfo_state, 0u, wave < BR_WAVE_COUNT ? wave : BR_WAVE_SINE);
}
/* Modulation is temporary: never write it back to a saved master setting. */
static uint32_t br_global_lfo_value(uint32_t target, uint32_t base, uint32_t maximum)
{
    uint32_t depth = br_mod_clamp_u7(br_master.global_lfo.depth);
    uint32_t wave = br_master.global_lfo.wave;
    int32_t signal, delta, result;
    if (!depth || br_master.global_lfo.target != target) return base;
    signal = br_mod_lfo(&br_global_lfo_state, 0u, wave < BR_WAVE_COUNT ? wave : BR_WAVE_SINE);
    delta = signal * (int32_t)depth * (int32_t)maximum / (32767 * 127);
    result = (int32_t)base + delta;
    return result < 0 ? 0u : (uint32_t)result > maximum ? maximum : (uint32_t)result;
}
/* The GLOBAL LFO's push on a 0..127 control it targets, in 1/256 of a step (0 when it targets something else). */
static int32_t br_global_lfo_delta_q8(uint32_t target)
{
    uint32_t depth = br_mod_clamp_u7(br_master.global_lfo.depth);
    uint32_t wave = br_master.global_lfo.wave;
    if (!depth || br_master.global_lfo.target != target) return 0;
    /* Runs inside br_gf_apply in RAM: a call to the flash copy would be out of a direct call's reach. */
    [[clang::always_inline]] return br_mod_lfo(&br_global_lfo_state, 0u, wave < BR_WAVE_COUNT ? wave : BR_WAVE_SINE) * (int32_t)depth * 256 / 32767;
}
static uint8_t br_active_raw_note[BR_PARTS], br_active_dsp_note[BR_PARTS];
static volatile uint32_t br_events[BR_EVENT_CAP];
/* Clock events: their receipt tick. Note on/off: the tick they are due (played time + BR_NOTE_DELAY_MS),
 * 0 = at once. */
static uint32_t br_event_timestamp[BR_EVENT_CAP];
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
static uint32_t br_event_generation[BR_EVENT_CAP];
static uint8_t br_clock_source_prev;
static uint32_t br_clock_generation_seen;
#endif
static volatile uint32_t br_event_read, br_event_write;
/* Played-note timing (br_engine_note_arrival, br_engine_note_clock): the foreground's due tick for the
 * note events it enqueues next (0 = at once), a request to apply every waiting note now, the current
 * half's start tick and frames rendered into it, and the current block's start tick. */
/* A played end that waits for its note's start has a slot of its own: one for each synth track, one for each
 * kit lane. The lanes are separate notes: one slot for the kit let the end of one drum fall on the hit of
 * the next, so of several drums struck together with ends that follow at once (a sequencer's drum notes
 * over MIDI) only the last was heard. */
#define BR_NOTE_HELD_SLOTS (BR_SYNTH_PARTS + BR_DRUM_LANES)
typedef struct {
    uint32_t due_next, half_tick, frames, block_tick, held_off[BR_NOTE_HELD_SLOTS];
    volatile uint32_t hurry;
    uint8_t clock_valid;
} br_note_timing_t;
static br_note_timing_t br_nt;   /* defined at the end of this file: other globals keep their addresses */
#define br_note_due_next br_nt.due_next
#define br_note_hurry br_nt.hurry
#define br_note_half_tick br_nt.half_tick
#define br_note_frames br_nt.frames
#define br_note_block_tick br_nt.block_tick
#define br_note_clock_valid br_nt.clock_valid
#define br_note_held_off br_nt.held_off
#define BR_NOTE_RING_SPARE 16u
#define BR_NOTE_DELAY_TICKS (BR_NOTE_DELAY_MS * 24000u)
#define BR_NOTE_TICKS_Q8 ((uint32_t)((24000000ull * 256u + FS / 2u) / FS))   /* timer ticks a frame, Q8 */
#define BR_NOTE_FRAMES_TICKS(f) (((uint32_t)(f) * BR_NOTE_TICKS_Q8 + 128u) >> 8)
static volatile uint32_t br_panic_parts;
static uint32_t br_dropped_events;
#ifdef BR_SPLIT_AUDIO
volatile uint32_t br_ready;
#else
static volatile uint32_t br_ready;
#endif
static uint32_t br_transport_prev;
/* MIDI Stop pauses musical state; local PLAY retains its restart semantics. */
static uint32_t br_midi_paused;
static uint8_t br_paused_song_mutes;
static uint8_t br_midi_paused_velocity[BR_SYNTH_PARTS];
static volatile uint32_t br_midi_transport_overflow;
static uint32_t br_metro_frames;
static uint32_t br_seq_frames[BR_PARTS], br_seq_gate_frames[BR_PARTS];
/* Internal clock: the part of a frame, in 1/1024, that the steps so far have left over (br_seq_step_carried). */
static uint32_t br_seq_carry[BR_PARTS];
static uint32_t br_seq_quarter;          /* the quarter note the steps in progress were measured with; 0: external clock */
static uint8_t br_seq_note[BR_PARTS], br_seq_tie[BR_PARTS], br_seq_next[BR_PARTS];
/* A bit per track: the sequencer has started a note on it since the transport last started from the top.
 * The track's own voice then belongs to the sequence; held notes on a POLY track ask for voices of their own. */
static uint8_t br_seq_sounded;
static uint8_t br_seq_deferred_off[BR_PARTS];
#define BR_SEQ_EVENT_SLOTS (BR_DRUM_LANES * 2u)
typedef struct {
    uint32_t remaining, cycle;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    uint32_t clock_base_duration;
#endif
    uint8_t step, lane;
} br_micro_event_t;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
/* Audio-owned follower and transport. song_position holds the pending
 * position message (0, BR_CLOCK_SPP_ZERO or 0xF2 for an unsupported seek). */
static struct {
    uint32_t enabled, invalid, block_offset, lead_frames, suspect_pause, wait_transport, song_position, late_edges;
    uint64_t phase_q16, phase_end_q16, period_q16, render_frame, arp_start_phase_q16, suspend_phase_q16;
    fm1_mct_anchor_t anchor;
    fm1_midi_clock_t follower;
    fm1_mcs_track_t track[BR_PARTS];
    fm1_mca_t arp[BR_SYNTH_PARTS];
    uint8_t arp_ready[BR_SYNTH_PARTS], arp_start_armed[BR_SYNTH_PARTS];
    uint8_t gap_block;   /* this block follows a half that was never rendered (fm1_mct_edge_late 3) */
    uint8_t pulse_tracks; /* tracks still following received pulses at the start of playback */
} br_clock_experiment;
#endif
/* The sequencer alone owns these slots. The mask is their only validity
 * marker. Clear it to discard all events without touching their payloads. */
_Static_assert(BR_SEQ_EVENT_SLOTS <= 8u, "microtiming mask capacity");
static uint8_t br_micro_active[BR_PARTS];
static br_micro_event_t br_micro_event[BR_PARTS][BR_SEQ_EVENT_SLOTS];
static uint8_t br_seq_started[BR_PARTS];
typedef struct { volatile uint32_t revision, step, elapsed, duration, unit; } br_record_position_t;
static br_record_position_t br_record_position[BR_PARTS];
static uint32_t br_seq_current_duration[BR_PARTS], br_seq_micro_unit[BR_PARTS];

volatile uint16_t br_seq_synth_length[BR_SYNTH_PARTS][BR_STEPS];
volatile uint8_t br_seq_synth_condition[BR_SYNTH_PARTS][BR_STEPS];
volatile uint8_t br_seq_synth_note[BR_SYNTH_PARTS][BR_STEPS];
volatile uint8_t br_seq_synth_velocity[BR_SYNTH_PARTS][BR_STEPS];
volatile uint16_t br_seq_kit_length[BR_STEPS][BR_DRUM_LANES];
volatile uint8_t br_seq_kit_condition[BR_STEPS][BR_DRUM_LANES];
volatile uint8_t br_seq_kit_velocity[BR_STEPS][BR_DRUM_LANES];
volatile uint8_t br_seq_kit_retrig[BR_STEPS][BR_DRUM_LANES];
#ifdef BR_SPLIT_AUDIO
volatile uint32_t br_kit_mute_mask, br_kit_solo_mask;
#endif
volatile uint8_t br_seq_kit_note[BR_STEPS][BR_DRUM_LANES] __attribute__((aligned(4)));   /* the lock table, read as words */
volatile uint8_t br_seq_kit_pitch[BR_STEPS][BR_DRUM_LANES];
volatile int8_t br_seq_synth_micro[BR_SYNTH_PARTS][BR_STEPS];
/* With the global delay its 4 KiB send buffer takes the pool room these arrays used on the SMK-37, so they go
 * back to .bss (which has the room when the SMK-37 is built with LLVM). */
#if BR_PRODUCT_SMK37 && defined(FM1_DEVICE) && !BR_FX_GLOBAL_DELAY
/* Pool RAM is not startup-cleared: br_step_metadata_clear initializes this
 * array before project restore and before the audio engine starts. */
volatile int8_t br_seq_kit_micro[BR_STEPS][BR_DRUM_LANES] __attribute__((section(".pool")));
#else
volatile int8_t br_seq_kit_micro[BR_STEPS][BR_DRUM_LANES];
#endif
volatile uint8_t br_seq_record_quantize[BR_PARTS];
volatile uint32_t br_fill_active;
static volatile uint32_t br_seq_clock[BR_PARTS];
static uint32_t br_seq_cycle[BR_SEQ_TRACKS], br_seq_rng[BR_SEQ_TRACKS];
/* Per track/kit lane: step + 1 whose next firing is skipped once (0 = none);
 * set by br_engine_record_skip for a note already heard live. */
static uint8_t br_seq_skip[BR_SEQ_TRACKS];
static uint32_t br_seq_lane_gate_frames[BR_PARTS][BR_DRUM_LANES];
typedef struct {
    uint32_t remaining, interval, gate;
    uint8_t count, step, setting, voice, velocity, pitch, pending;
} br_retrig_t;
static br_retrig_t br_retrig[BR_DRUM_LANES];

static uint8_t br_seq_prev_condition_valid[BR_SEQ_TRACKS];
static uint8_t br_seq_prev_condition_result[BR_SEQ_TRACKS];

#ifdef BR_SPLIT_AUDIO
#if BR_AUDIO_FUSION_ONLY_BUILD
static volatile uint32_t br_pipeline_source_deadline_tick;
static volatile uint32_t br_pipeline_source_deadline_valid;
static volatile uint32_t br_pipeline_uncontained_fault;
/* Kept as an always-null test visibility hook; the device frame buffers and
 * all mode-specific ownership state are absent in this profile. */
static br_pipeline_frame_t *br_pipeline_previous;
#define br_pipeline_mode 0u
#define br_pipeline_enabled 0u

static uint32_t br_pipeline_note_worker_reset(uint32_t reset_confirmed)
{
    return fm1_cpu1_worker_note_reset_confirmation(
        &br_pipeline_uncontained_fault, reset_confirmed);
}

#if defined(BR_DIAGNOSTIC_TEST) && defined(BR_SPLIT_AUDIO)
void br_engine_pipeline_test_uncontained_fault_latch(void)
{
    (void)br_pipeline_note_worker_reset(0u);
}
#endif

uint32_t br_engine_pipeline_uncontained_fault_get(void)
{
    uint32_t uncontained = br_pipeline_uncontained_fault;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (fm1_cpu1_worker_uncontained_fault_get()) uncontained = 1u;
#endif
    return uncontained;
}

uint32_t br_engine_pipeline_mode_get(void) { return 0u; }
uint32_t br_engine_pipeline_generation_get(void) { return 0u; }
void br_engine_pipeline_source_deadline_set(uint32_t absolute_tick)
{
    br_pipeline_source_deadline_tick = absolute_tick;
    br_pipeline_source_deadline_valid = 1u;
}
void br_engine_pipeline_source_deadline_clear(void)
{
    br_pipeline_source_deadline_valid = 0u;
}
uint32_t br_engine_pipeline_mode_set(uint32_t mode) { return mode == 0u; }
void br_engine_pipeline_begin(br_pipeline_frame_t *previous, int32_t *out, uint32_t n)
{ (void)previous; (void)out; (void)n; }
uint32_t br_engine_pipeline_finish(void) { return 1u; }
uint32_t br_engine_pipeline_capture(br_pipeline_frame_t *current,
                                    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{ (void)current; (void)bus; (void)n; return 0u; }
void br_engine_pipeline_reset(void) { }
static inline void br_engine_pipeline_process_pending(void) { }
static inline void br_engine_pipeline_process_hybrid_pending(void) { }
#else
static br_pipeline_frame_t *br_pipeline_previous;
static int32_t *br_pipeline_out;
static uint32_t br_pipeline_frames, br_pipeline_enabled, br_pipeline_processed;
static volatile uint32_t br_pipeline_mode;
static volatile uint32_t br_pipeline_generation;
static volatile uint32_t br_pipeline_source_deadline_tick;
static volatile uint32_t br_pipeline_source_deadline_valid;
static uint32_t br_pipeline_reverse_started;
static uint32_t br_pipeline_hybrid_started;
static volatile uint32_t br_pipeline_uncontained_fault;
static uint32_t br_audio_source_remaining_ticks(void);

static uint32_t br_pipeline_note_worker_reset(uint32_t reset_confirmed)
{
    return fm1_cpu1_worker_note_reset_confirmation(
        &br_pipeline_uncontained_fault, reset_confirmed);
}

#if defined(BR_DIAGNOSTIC_TEST) && defined(BR_SPLIT_AUDIO)
void br_engine_pipeline_test_uncontained_fault_latch(void)
{
    (void)br_pipeline_note_worker_reset(0u);
}
#endif

uint32_t br_engine_pipeline_uncontained_fault_get(void)
{
    uint32_t uncontained = br_pipeline_uncontained_fault;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (fm1_cpu1_worker_uncontained_fault_get()) uncontained = 1u;
#endif
    return uncontained;
}

uint32_t br_engine_pipeline_mode_get(void) { return br_pipeline_mode; }
uint32_t br_engine_pipeline_generation_get(void) { return br_pipeline_generation; }
void br_engine_pipeline_source_deadline_set(uint32_t absolute_tick)
{
    br_pipeline_source_deadline_tick = absolute_tick;
    br_pipeline_source_deadline_valid = 1u;
}
void br_engine_pipeline_source_deadline_clear(void)
{
    br_pipeline_source_deadline_valid = 0u;
}
uint32_t br_engine_pipeline_mode_set(uint32_t mode)
{
    if (mode > 3u) return 0u;
    br_pipeline_mode = mode;
    br_engine_pipeline_reset();
    return 1u;
}

void br_engine_pipeline_begin(br_pipeline_frame_t *previous, int32_t *out, uint32_t n)
{
    br_pipeline_previous = previous;
    br_pipeline_out = out;
    br_pipeline_frames = n;
    /* The warm-up block still belongs to the pipeline: it renders source
     * jobs on CPU1 while CPU0 emits silence for the not-yet-available FX
     * frame. A null previous frame means silence, not legacy scheduling. */
    br_pipeline_enabled = out && n == BR_BLOCK;
    br_pipeline_processed = 0u;
    br_pipeline_reverse_started = 0u;
    br_pipeline_hybrid_started = 0u;
}

static void br_engine_pipeline_process_pending(void)
{
    if (!br_pipeline_enabled || br_pipeline_processed) return;
    br_pipeline_reverse_started = 0u;
    if (br_pipeline_previous && br_pipeline_previous->valid &&
        br_pipeline_previous->frames == br_pipeline_frames) {
        if (br_pipeline_mode == 2u) {
            br_pipeline_reverse_started = br_fx_process_pipeline_reverse_start(
                br_pipeline_previous->bus, br_pipeline_previous->key,
                &br_pipeline_previous->controls, br_pipeline_out, br_pipeline_frames);
        } else {
#if defined(FM1_DEVICE)
            typedef void (*br_fx_pipeline_fn)(int32_t [BR_PARTS][BR_BLOCK],
                int32_t [BR_PARTS][BR_BLOCK], const br_pipeline_controls_t *,
                int32_t *, uint32_t);
            void *volatile target = (void *)&br_fx_process_pipeline;
            ((br_fx_pipeline_fn)target)(br_pipeline_previous->bus,
                br_pipeline_previous->key, &br_pipeline_previous->controls,
                br_pipeline_out, br_pipeline_frames);
#else
            br_fx_process_pipeline(br_pipeline_previous->bus, br_pipeline_previous->key,
                &br_pipeline_previous->controls, br_pipeline_out, br_pipeline_frames);
#endif
        }
    } else {
        uint32_t i;
        for (i = 0; i < br_pipeline_frames * 2u; ++i) br_pipeline_out[i] = 0;
    }
    br_pipeline_processed = 1u;
}

/* Hybrid mode may only publish its composite CPU1 task after the current
 * source queue has been fully initialized and made visible. Unlike mode 2,
 * this is called from br_engine_render() after that queue publication. */
static void br_engine_pipeline_process_hybrid_pending(void)
{
    uint32_t fx_valid;
    if (!br_pipeline_enabled || br_pipeline_processed ||
        br_pipeline_mode != 3u) return;
    fx_valid = br_pipeline_previous && br_pipeline_previous->valid &&
        br_pipeline_previous->frames == br_pipeline_frames;
    if (!fx_valid) {
        uint32_t i;
        for (i = 0; i < br_pipeline_frames * 2u; ++i)
            br_pipeline_out[i] = 0;
    }
    br_pipeline_hybrid_started = br_fx_process_pipeline_hybrid_start(
        fx_valid ? br_pipeline_previous->bus : 0,
        fx_valid ? br_pipeline_previous->key : 0,
        fx_valid ? &br_pipeline_previous->controls : 0,
        br_pipeline_out, br_pipeline_frames, fx_valid, &br_audio_source_queue);
    /* A 0 return means the fixed task was not submitted; FX has already
     * completed serially (or warm-up is silent), so never process it again. */
    br_pipeline_processed = 1u;
}

uint32_t br_engine_pipeline_finish(void)
{
    if (br_pipeline_enabled && br_pipeline_processed) {
        uint32_t worker_started =
            (br_pipeline_mode == 2u && br_pipeline_reverse_started) ||
            (br_pipeline_mode == 3u && br_pipeline_hybrid_started);
        if (worker_started) {
            uint32_t finish_status;
            uint32_t remaining = br_audio_source_remaining_ticks();
            finish_status = br_fx_process_pipeline_reverse_finish(br_pipeline_out,
                    br_pipeline_frames, remaining);
            if (finish_status != 1u) {
#if defined(FM1_DEVICE) || defined(BR_SOURCE_QUEUE_TEST)
                br_audio_source_worker_fault = 1u;
#endif
                if (finish_status == 2u) {
                    /* CPU1 may still own this buffer; keep it untouched. */
                    (void)br_pipeline_note_worker_reset(0u);
                    return 2u;
                }
            }
            if (br_pipeline_mode == 2u) br_pipeline_reverse_started = 0u;
            if (br_pipeline_mode == 3u) br_pipeline_hybrid_started = 0u;
            return finish_status;
        }
        return 1u;
    }
    br_engine_pipeline_process_pending();
    return 1u;
}

uint32_t br_engine_pipeline_capture(br_pipeline_frame_t *current,
                                    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    uint32_t p;
    if (!current || !bus || n != BR_BLOCK) {
        if (current) current->valid = 0u;
        return 0u;
    }
    for (p = 0; p < BR_PARTS; ++p) {
        uint32_t i;
        for (i = 0; i < BR_BLOCK; ++i) {
            current->bus[p][i] = bus[p][i];
            current->key[p][i] = br_comp_key_row(p)[i];
        }
    }
    br_fx_capture_pipeline_controls(&current->controls);
    current->frames = n;
    current->valid = 1u;
    return 1u;
}

void br_engine_pipeline_reset(void)
{
    ++br_pipeline_generation;
    br_pipeline_previous = 0;
    br_pipeline_out = 0;
    br_pipeline_frames = br_pipeline_enabled = br_pipeline_processed = 0u;
    br_pipeline_reverse_started = 0u;
    br_pipeline_hybrid_started = 0u;
}
#endif /* BR_AUDIO_FUSION_ONLY_BUILD */
#else
uint32_t br_engine_pipeline_uncontained_fault_get(void) { return 0u; }
void br_engine_pipeline_source_deadline_set(uint32_t absolute_tick)
{
    (void)absolute_tick;
}
void br_engine_pipeline_source_deadline_clear(void) { }
#endif

static uint32_t br_bound(uint32_t x, uint32_t hi) { return x > hi ? hi : x; }
/* A track's modulated TIMBRE, MORPH or HARMONICS for its engine, in Q15: the rounded control `whole` as it has
 * always been scaled, plus what the rounding dropped. With no modulation that is zero. */
static inline uint16_t br_fine_q15(uint32_t part, uint32_t which, uint32_t whole)
{ return (uint16_t)br_scale_7bit_q15_fine(br_bound(whole, 127u), br_mod_state[part].fine[which]); }

static uint32_t br_audio_kit_job_slot(uint32_t lane_mask)
{
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
    uint32_t lane;
    for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
        if (lane_mask == (1u << lane)) return lane;
#endif
    return lane_mask == BR_KIT_LANES_B ? 1u : 0u;
}

#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
static void *br_plaits_kit_pair_state(uint32_t p, uint32_t lanes)
{
    return br_dsp[p].plaits_kit_pair + (lanes == BR_KIT_LANES_B ? PLAITS_KIT_STATE_BYTES : 0u);
}

static void *br_plaits_kit_lane_state(uint32_t p, uint32_t lane)
{
    return br_dsp[p].plaits_kit_quad + lane * PLAITS_KIT_STATE_BYTES;
}

static void *br_plaits_kit_job_state(uint32_t p, uint32_t lane_mask)
{
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
    uint32_t lane;
    for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
        if (lane_mask == (1u << lane)) return br_plaits_kit_lane_state(p, lane);
#endif
    return br_plaits_kit_pair_state(p, lane_mask);
}

static int br_plaits_kit_pair_quiet(uint32_t p)
{
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
    uint32_t lane;
    for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
        if (!plaits_kit_quiet_mask(br_plaits_kit_lane_state(p, lane),
                                   1u << lane)) return 0;
    return 1;
#else
    return plaits_kit_quiet_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_A), BR_KIT_LANES_A) &&
           plaits_kit_quiet_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_B), BR_KIT_LANES_B);
#endif
}
#endif

/* Tempo-derived frame counts are shared by sequencer steps, note gates, and
 * all four kit lanes. Cache the exact integer quarter-note result so a kit
 * block does not repeat the same runtime divide for each lane. */
static uint32_t br_tempo_cached_bpm = 0xFFFFFFFFu;
static uint32_t br_tempo_cached_quarter;

static uint32_t br_tempo_quarter_frames(void)
{
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled && br_clock_experiment.period_q16) {
        uint64_t quarter = br_clock_experiment.period_q16 * 24u >> 16;
        if (quarter && quarter <= UINT32_MAX) return (uint32_t)quarter;
    }
#endif
    uint32_t bpm = br_bound(br_bpm, BR_BPM_MAX);
    if (bpm < BR_BPM_MIN) bpm = BR_BPM_MIN;
    if (bpm != br_tempo_cached_bpm) {
        br_tempo_cached_bpm = bpm;
        br_tempo_cached_quarter = (FS * 60u) / bpm;
    }
    return br_tempo_cached_quarter;
}

static uint32_t br_q15(uint32_t value)
{
    return br_scale_7bit_q15_exact(br_bound(value, 127u));
}

/* `br_env_t.level` is not read after note start. Reuse its word to cache the
 * four live seven-bit controls that determine the attack/decay/release curve.
 * This avoids rebuilding the same scaled durations on every source block;
 * a changed effective control still takes effect on the very next refresh. */
static uint32_t br_env_curve_control_key(const br_sound_t *s)
{
    uint32_t attack = br_bound(s->attack, 127u);
    uint32_t decay = br_bound(s->decay, 127u);
    uint32_t release = br_bound(s->release, 127u);
    uint32_t sustain = br_bound(s->sustain, 127u);
    return attack | (decay << 7) | (release << 14) | (sustain << 21) | ((s->amp_mode != 0u) << 28);
}

/* Control snapshots are word aligned and made of whole words. The firmware
 * memcmp compares a byte at a time. These callers need only equality, so
 * check four words at a time and stop at the first changed group. */
static __attribute__((noinline)) uint32_t br_audio_snapshot_equal(
    const void *a, const void *b, uint32_t bytes)
{
    typedef uint32_t word_t __attribute__((__may_alias__));
    if (((uintptr_t)a | (uintptr_t)b | bytes) & 3u)
        return !memcmp(a, b, bytes);
    const word_t *x = (const word_t *)a, *y = (const word_t *)b;
    while (bytes >= 16u) {
        if (x[0] != y[0] || x[1] != y[1] || x[2] != y[2] || x[3] != y[3])
            return 0u;
        x += 4; y += 4; bytes -= 16u;
    }
    while (bytes) {
        if (*x++ != *y++) return 0u;
        bytes -= 4u;
    }
    return 1u;
}

/* Snapshot lane gains and gates once on CPU0 after controls/events are applied,
 * then share immutable controls across each kit's split render jobs. */
/* Freeze the detector source with its compressor controls before any source
 * worker starts. The same snapshot travels with pipelined bus/key audio. */
BR_POLY_COLD static void br_snapshot_source_compressor(void)
{
    uint32_t before = br_master.revision, after;
    br_compressor_config_t c;
    if (before & 1u) return;
    c.source = br_master.comp.source; c.threshold = br_master.comp.threshold;
    c.ratio = br_master.comp.ratio; c.makeup = br_master.comp.makeup;
    c.attack = br_master.comp.attack; c.release = br_master.comp.release;
    c.hold = br_master.comp.hold; c.mix = br_master.comp.mix;
    RING_PUBLISH(); after = br_master.revision;
    if (before != after || (after & 1u)) return;
    if (c.source >= BR_COMP_SOURCE_COUNT) c.source = BR_COMP_OFF;
    c.mix = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_MIX, c.mix, 127u);
    c.threshold = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_THRESHOLD, c.threshold, 48u);
    c.makeup = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_MAKEUP, c.makeup, 24u);
    c.attack = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_ATTACK, c.attack, 127u);
    c.release = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_RELEASE, c.release, 127u);
    c.hold = br_global_lfo_value(BR_GLOBAL_TARGET_COMP_HOLD, c.hold, 127u);
    /* The compressor caches by revision; advance an even generation whenever
     * effective controls change, including changes caused solely by the LFO. */
    if (br_source_compressor_revision == 0xffffffffu ||
        !br_audio_snapshot_equal(&c, &br_source_compressor, sizeof c)) {
        br_source_compressor = c;
        br_source_compressor_revision = br_source_compressor_revision == 0xffffffffu ? 0u : br_source_compressor_revision + 2u;
        RING_PUBLISH();
    }
}

/* The only gate inputs are the live kit limit and the four step lengths
 * in samples. Once the obsolete tempo conversion is gone, computing four
 * levels and limits is cheaper here than building and comparing a key.
 * Leave the old per-lane gate words in the saved session untouched. */
BR_POLY_COLD static void br_prepare_kit_source_controls(void)
{
    uint32_t p, has_kit = 0u;
    for (p = 0; p < BR_PARTS; ++p)
        if (br_mode[p] == 4u) has_kit = 1u;
    if (!has_kit) return;
    {
        uint32_t key_lane = br_comp_source_drum_lane(br_source_compressor.source);
        for (p = 0; p < BR_PARTS; ++p) {
            br_sound_t *sound = &br_effective_sound[p];
            sound->drum_key_lane = key_lane;
            if (br_mode[p] != 4u) continue;
            br_kit_source_controls_prepare(br_cached_lane[p], br_seq_lane_gate_frames[p],
                sound->level, sound->mute, br_gate_samples(sound->gate),
                &br_audio_kit_source_controls[p]);
            {
                uint32_t q6 = br_audio_preset_gain(sound->preset);
                uint32_t lane;
                if (q6 < 64u) {
                    for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                        br_audio_kit_source_controls[p].level[lane] =
                            (br_audio_kit_source_controls[p].level[lane] * q6 + 32u) >> 6;
                }
            }
        }
    }
}

/* The compressor sidechain can consume one drum lane as its detector source.
 * In the opt-in non-pipeline path, only that lane needs a key scratch row;
 * all other key writes and reductions are unobservable. */
static uint32_t br_audio_kit_key_elision_active(void)
{
    return br_pipeline_enabled ? 0u : 1u;
}

static uint32_t br_audio_kit_key_lane_mask(uint32_t slot)
{
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
    return slot < BR_DRUM_LANES ? (1u << slot) : 0u;
#else
    return slot == 0u ? BR_KIT_LANES_A :
           slot == 1u ? BR_KIT_LANES_B : 0u;
#endif
}

/* The job builder can run from RAM and the finalizer from flash. Keep
 * the selector local to both callers on that profile. */
#if BR_CONTROL_RAM
static inline __attribute__((always_inline))
#else
static
#endif
int32_t *br_audio_kit_key_output(uint32_t p, uint32_t slot, uint32_t lane_mask)
{
    if (p >= BR_PARTS || slot >= BR_AUDIO_KIT_JOB_LANES) return 0;
    if (!br_pipeline_enabled) {
        const uint32_t source = br_source_compressor.source;
#if BR_AUDIO_KIT_BYPASS_KEY_ELISION
        /* FX uses this same frozen effective snapshot. Its bypass resets the
         * detector, so a bypassed block cannot consume a drum key. */
        if (!br_source_compressor.mix ||
            (!br_source_compressor.ratio && !br_source_compressor.makeup))
            return 0;
#endif
        if (p != BR_DRUM_PART || br_mode[p] != 4u ||
            source < BR_COMP_DRUM_1 || source > BR_COMP_DRUM_4 ||
            !(lane_mask & (1u << (source - BR_COMP_DRUM_1))))
            return 0;
    }
#if !BR_KIT_KEY_ROWS
    /* The selected lane is the detector source, including its retrigger
     * tail. The finalizer copies it before clipping the combined kit. */
    return br_audio_kit_partial[0][slot];
#else
    /* Only the selected lane gets a non-null destination. All lane jobs
     * finish before the finalizer reads it, including on a serial retry. */
    return br_audio_kit_key_partial[BR_AUDIO_COMPACT_SCRATCH ? 0u : slot];
#endif
}

BR_POLY_COLD static void br_copy_sound(br_sound_t *d, volatile br_sound_t *s)
{
    d->preset = s->preset; d->timbre = s->timbre; d->color = s->color;
    d->tune = s->tune; d->level = s->level; d->attack = s->attack;
    d->decay = s->decay; d->sustain = s->sustain; d->release = s->release;
    d->drive = s->drive; d->delay = s->delay; d->reverb = s->reverb;
    d->mute = s->mute; d->filter = s->filter;
    d->filter_resonance = s->filter_resonance;
    d->filter_keytrack = s->filter_keytrack;
    d->filter_env_depth = s->filter_env_depth;
    d->timbre_mod = s->timbre_mod; d->fm_mod = s->fm_mod;
    d->morph_mod = s->morph_mod;
    d->harmonics_mod = s->harmonics_mod;
    d->portamento = s->portamento; d->glide_mode = s->glide_mode; d->amp_mode = s->amp_mode; d->lpg_gate = s->lpg_gate;
    d->drum_snap = s->drum_snap;
    d->plaits_harmonics = s->plaits_harmonics; d->plaits_aux = s->plaits_aux;
    d->pan = s->pan;
    d->gate = s->gate;
    d->drum_voice_mask = s->drum_voice_mask & BR_DRUM_CHOICE_MASK;
    d->drum_key_lane = 0u;
}

BR_POLY_COLD static void br_copy_mod(br_mod_config_t *d, volatile br_mod_config_t *s)
{
    uint32_t i;
    d->attack = s->attack; d->decay = s->decay; d->sustain = s->sustain;
    d->release = s->release; d->amount = s->amount; d->target = s->target;
    d->loop = s->loop; d->retrigger = s->retrigger;
    for (i = 0; i < BR_LFOS; ++i) {
        d->lfo[i].wave = s->lfo[i].wave; d->lfo[i].rate = s->lfo[i].rate;
        d->lfo[i].depth = s->lfo[i].depth; d->lfo[i].target = s->lfo[i].target;
    }
    for (i = 0; i < BR_EFFECTIVE_ROUTES; ++i) {
        d->route[i].source = s->route[i].source; d->route[i].target = s->route[i].target;
        d->route[i].amount = s->route[i].amount; d->route[i].enabled = s->route[i].enabled;
    }
}

BR_POLY_COLD static void br_copy_fx(br_fx_config_t *d, volatile br_fx_config_t *s)
{
    d->drive_mode = s->drive_mode; d->drive_gain = s->drive_gain; d->drive_tone = s->drive_tone;
    d->delay_engine = s->delay_engine;
    d->delay_time = s->delay_time; d->delay_feedback = s->delay_feedback;
    d->mod_engine = s->mod_engine; d->mod_rate = s->mod_rate;
    d->mod_depth = s->mod_depth; d->mod_mix = s->mod_mix;
}

BR_POLY_COLD static uint32_t br_mod_has_active_target(const br_mod_config_t *mod,
                                         const br_sound_t *sound)
{
    uint32_t i;
    for (i = 0; i < BR_LFOS; ++i)
        if (mod->lfo[i].depth && br_mod_target_supported(sound->preset, mod->lfo[i].target)) return 1u;
    if (mod->amount && br_mod_target_supported(sound->preset, mod->target))
        return 1u;
    if (sound->filter_env_depth && br_mod_target_supported(sound->preset, BR_TARGET_FILTER))
        return 1u;
    for (i = 0; i < BR_EFFECTIVE_ROUTES; ++i) {
        const br_route_config_t *r = &mod->route[i];
        if (r->enabled && r->amount && br_mod_source_active(r->source) &&
            br_mod_target_supported(sound->preset, r->target)) return 1u;
    }
    return 0u;
}

/* Send levels (DELAY, REVERB, MOD MIX) change in small steps, a block at a time, instead of jumping:
 * a quick turn of a knob that moves a send by 30 would otherwise step the wet mix by a quarter in one
 * go, which clicks. The knob's own value is walked toward its target; anything a modulator adds on top
 * is applied as it comes. DRIVE is smoothed per sample inside its own stage. */
static uint8_t br_send_now[BR_PARTS][3];
static uint8_t br_send_ready[BR_PARTS];
BR_COLD_SIZE static BR_CONTROL_CODE uint32_t br_send_walk(uint32_t *value, uint32_t base, uint8_t *now, uint32_t step)
{
    uint32_t cur = *now;
    int32_t delta = (int32_t)*value - (int32_t)base, out;
    if (base > 127u) base = 127u;
    if (cur < base) cur = base - cur > step ? cur + step : base;
    else if (cur > base) cur = cur - base > step ? cur - step : base;
    *now = (uint8_t)cur;
    out = (int32_t)cur + delta;
    *value = (uint32_t)(out < 0 ? 0 : out > 127 ? 127 : out);
    return cur != base;
}
BR_POLY_COLD static BR_CONTROL_CODE void br_smooth_sends(void)
{
    uint32_t p;
    for (p = 0; p < BR_PARTS; ++p) {
        br_sound_t *s = &br_effective_sound[p];
        br_fx_config_t *f = &br_effective_fx[p];
        uint32_t moving;
        if (!br_send_ready[p]) {
            br_send_now[p][0] = (uint8_t)(br_cached_sound[p].delay > 127u ? 127u : br_cached_sound[p].delay);
            br_send_now[p][1] = (uint8_t)(br_cached_sound[p].reverb > 127u ? 127u : br_cached_sound[p].reverb);
            br_send_now[p][2] = (uint8_t)(br_cached_fx[p].mod_mix > 127u ? 127u : br_cached_fx[p].mod_mix);
            br_send_ready[p] = 1u;
            continue;
        }
        moving = br_send_walk(&s->delay, br_cached_sound[p].delay, &br_send_now[p][0], 1u);
        moving |= br_send_walk(&s->reverb, br_cached_sound[p].reverb, &br_send_now[p][1], 2u);
        moving |= br_send_walk(&f->mod_mix, br_cached_fx[p].mod_mix, &br_send_now[p][2], 1u);
        if (moving) br_effective_valid[p] = 0u;       /* rebuild next block, then keep walking */
    }
}

volatile uint8_t br_mpe_part;
volatile int16_t br_mpe_bend_q7[BR_MPE_CHANNELS];
volatile uint8_t br_mpe_pressure[BR_MPE_CHANNELS], br_mpe_slide[BR_MPE_CHANNELS];
volatile int32_t br_midi_bend_q7[BR_SYNTH_PARTS];
#if BR_CAP_WHEELS
volatile int32_t br_smk_bend_q7[BR_SYNTH_PARTS];
volatile uint8_t br_smk_mod_wheel[BR_SYNTH_PARTS];
volatile uint8_t br_smk_wheel_amount;
volatile uint8_t br_smk_wheel_target;          /* SMK_WHEEL_FILTER (0) by default */
#endif

BR_POLY_COLD static void br_build_effective(uint32_t p)
{
#if BR_CAP_WHEELS
    static uint16_t applied[BR_PARTS];
    uint8_t wheel = p < BR_SYNTH_PARTS ? br_smk_mod_wheel[p] : 0;
    uint8_t target = br_smk_wheel_target;
    if (applied[p] != (uint16_t)(wheel | target << 8)) {     /* the wheel or its target moved */
        applied[p] = (uint16_t)(wheel | target << 8);
        br_effective_valid[p] = 0u;
    }
    /* LFO 1 / LFO 2 RATE: the push goes in through the modulation state, in the knob's Q8 units. */
    for (uint32_t j = 0; j < BR_LFOS; ++j)
        br_mod_state[p].lfo_rate_wheel[j] = target == SMK_WHEEL_LFO1_RATE + j ?
            smk_wheel_lfo_rate_q8(br_cached_mod[p].lfo[j].rate, wheel) : 0;
#endif
    if (br_cached_mod_inactive[p] && br_effective_valid[p]) return;
    int32_t amp = (int32_t)br_env[p].amp;
    for (uint32_t i = 0; i < BR_EFFECTIVE_ROUTES; ++i)
        if (br_cached_mod[p].route[i].enabled && br_cached_mod[p].route[i].source == BR_SOURCE_GLOBAL_LFO) {
            br_mod_state[p].global_lfo = br_global_lfo_signal();
            break;
        }
    br_mod_state[p].song[0] = br_song_value[0]; br_mod_state[p].song[1] = br_song_value[1];
    br_mod_effective(&br_mod_state[p], &br_cached_mod[p], &br_cached_sound[p],
                     &br_cached_fx[p], amp, &br_effective_sound[p], &br_effective_fx[p],
                     &br_pitch_mod_q7[p]);
    br_level_raw[p] = (uint8_t)br_bound(br_effective_sound[p].level, 127u);
#if BR_CAP_WHEELS
    if (wheel) {
        br_sound_t *e = &br_effective_sound[p];
        if (target == SMK_WHEEL_TIMBRE) e->timbre = smk_wheel_toward_max(e->timbre, wheel);
        else if (target == SMK_WHEEL_HARMONICS) e->plaits_harmonics = smk_wheel_toward_max(e->plaits_harmonics, wheel);
        else if (target == SMK_WHEEL_MORPH) e->color = smk_wheel_toward_max(e->color, wheel);
        else if (target == SMK_WHEEL_OSC_MIX) e->plaits_aux = smk_wheel_toward_max(e->plaits_aux, wheel);
        /* the wheel's push is in whole steps: the modulation's fraction no longer belongs to the value */
        if (target == SMK_WHEEL_TIMBRE) br_mod_state[p].fine[BR_FINE_TIMBRE] = 0;
        else if (target == SMK_WHEEL_HARMONICS) br_mod_state[p].fine[BR_FINE_HARMONICS] = 0;
        else if (target == SMK_WHEEL_MORPH) br_mod_state[p].fine[BR_FINE_COLOR] = 0;
    }
#endif
    if (br_cached_mod_inactive[p]) br_effective_valid[p] = 1u;
}

/* Fractional steps: a segment of N samples moves pos by ceil(span/N) each
 * sample and lands exactly on its end on or just before sample N. */
BR_POLY_COLD static void br_env_set_decay(br_env_t *e)
{
    e->decay_target = br_env_pos(e->sustain);
    e->decay_step = (BR_ENV_POS_TOP - e->decay_target + e->decay - 1u) / e->decay;
}

/* Release always takes the release time, whatever level it starts from. */
BR_POLY_COLD static void br_env_set_release(br_env_t *e)
{
    uint32_t start = br_env_pos(e->release_start);
    if (e->release_step_start != e->release_start) {
        e->release_step_start = e->release_start;
        e->pos = start;
    }
    e->release_step = (start + e->release - 1u) / e->release;
}

BR_POLY_COLD static void br_env_start_state(br_env_t *e, uint32_t note, uint32_t velocity,
                               const br_sound_t *s, uint32_t keep_amp)
{
    uint32_t new_velocity = br_bound(velocity, 127u);
    uint32_t amp = keep_amp && e->stage != BR_ENV_OFF ? e->amp : 0u;
    if (keep_amp) {
        uint32_t velocity_gain_q15 =
            (new_velocity * 32768u + 63u) / 127u;
        if (e->stage == BR_ENV_OFF) {
            e->velocity_gain_q15 = velocity_gain_q15;
            e->velocity_gain_target_q15 = velocity_gain_q15;
            e->velocity_gain_ramp_left = 0u;
            e->velocity_gain_step = 0;
        } else if (new_velocity != e->velocity) {
            e->velocity_gain_target_q15 = velocity_gain_q15;
            e->velocity_gain_ramp_left = BR_ENV_VELOCITY_RAMP_SAMPLES;
            e->velocity_gain_step =
                ((int32_t)velocity_gain_q15 - (int32_t)e->velocity_gain_q15) /
                (int32_t)BR_ENV_VELOCITY_RAMP_SAMPLES;
        }
    }
    e->stage = BR_ENV_ATTACK; e->note = note;
    e->lpg_gate_remaining = s->amp_mode ? br_lpg_gate_samples(s->lpg_gate) : 0u;
    e->velocity = new_velocity;
    /* The first br_env_refresh (every render runs it before advancing)
     * sets up all segments: no key or time matches these values. */
    e->level = UINT32_MAX;
    e->attack = e->decay = e->release = 0u;
    e->amp = amp; e->pos = amp << 16; e->release_start = 0;
    e->release_step_start = UINT32_MAX;   /* set up at the first release refresh */
}

BR_POLY_COLD static void br_env_start(uint32_t p, uint32_t note, uint32_t velocity,
                         const br_sound_t *s, uint32_t keep_amp)
{
    br_env_start_state(&br_env[p], note, velocity, s, keep_amp);
}

BR_POLY_COLD static uint32_t br_map_pitch_q7(uint32_t p, uint32_t raw_note)
{
    /* Legacy scale and transpose fields remain serialized for project format
     * compatibility, but no longer affect playback. */
    int32_t base_tune = br_cached_sound[p].tune;
    if (base_tune < -48) base_tune = -48;
    if (base_tune > 48) base_tune = 48;
    int32_t pitch = ((int32_t)raw_note + base_tune) * 128 + br_pitch_mod_q7[p];
    if (p < BR_SYNTH_PARTS) pitch += br_midi_bend_q7[p];
#if BR_CAP_WHEELS && defined(FM1_DEVICE)
    if (p < BR_SYNTH_PARTS) pitch += br_smk_bend_q7[p];
#endif
    if (pitch < 0) pitch = 0;
    if (pitch > 127 * 128) pitch = 127 * 128;
    return (uint32_t)pitch;
}

static uint32_t br_map_note(uint32_t p, uint32_t raw_note)
{
    return (br_map_pitch_q7(p, raw_note) + 64u) / 128u;
}

BR_POLY_COLD static void br_snapshot(uint32_t p)
{
    uint32_t tries, before, after, i;
    br_part_t *part = &br_part[p];
    br_sound_t sound;
    br_mod_config_t mod;
    br_fx_config_t fx;
    uint32_t lane[BR_DRUM_LANES];
    for (tries = 0; tries < 2u; ++tries) {
        before = part->revision;
        if (before & 1u) continue;
        if (before == br_cached_revision[p]) return;
        br_copy_sound(&sound, &part->sound);
        if (br_solo_mask && !(br_solo_mask & (1u << p))) sound.mute = 1u;
        if (br_song_live & (1u << p) & 7u) sound.mute = 1u;   /* the song block mutes this track */
        br_copy_mod(&mod, &part->mod);
        br_copy_fx(&fx, &part->fx);
        {
            /* Snapshot these with the drum part revision so source workers
             * see one coherent set of effective gains for the whole block. */
            uint32_t kit_mute = p == BR_DRUM_PART ? br_kit_mute_mask | ((br_song_live >> 3) & 15u) : 0u;
            uint32_t kit_solo = p == BR_DRUM_PART ? br_kit_solo_mask & BR_DRUM_ALL_MASK : 0u;
            for (i = 0; i < BR_DRUM_LANES; ++i) {
                uint32_t excluded = p == BR_DRUM_PART &&
                    ((kit_mute & (1u << i)) ||
                     (kit_solo && !(kit_solo & (1u << i))));
                lane[i] = excluded ? 0u : part->lane_level[i];
            }
        }
        after = part->revision;
        if (before == after && !(after & 1u)) {
            if (!br_preset_allowed_on_part(p, sound.preset))
                sound.preset = br_default_part_preset(p);
            br_cached_sound[p] = sound;
            br_cached_mod[p] = mod;
            br_cached_fx[p] = fx;
            for (i = 0; i < BR_DRUM_LANES; ++i) {
                br_cached_lane[p][i] = lane[i];
            }
            br_cached_revision[p] = after;
            br_cached_mod_inactive[p] =
                (uint8_t)!br_mod_has_active_target(&mod, &sound);
            br_effective_valid[p] = 0u;
            return;
        }
    }
}

static uint32_t br_pack_event(uint32_t op, uint32_t part, uint32_t note, uint32_t vel)
{
    return (op << 30) | ((part & 3u) << 28) | ((note & 127u) << 21) | ((vel & 127u) << 14);
}

BR_POLY_COLD static void br_enqueue_timed(uint32_t event, uint32_t timestamp)
{
    uint32_t w = br_event_write, r = br_event_read;
    if (w - r >= BR_EVENT_CAP) {
        ++br_dropped_events;
        if ((event >> 30) == 0u) br_midi_transport_overflow = 1u;
        if ((event >> 30) == BR_EVENT_OFF || (event >> 30) == BR_EVENT_STOP) {
            uint32_t p = (event >> 28) & 3u;
            uint32_t note = (event >> 21) & 127u, vel = (event >> 14) & 127u;
            uint32_t mask = (event >> 30) == BR_EVENT_STOP && p == 3u && note == 127u && vel == 127u
                ? 15u : 1u << p;
            br_panic_parts |= mask;
        }
        return;
    }
    /* Played notes wait in this ring until they are due; when it runs low on room, everything waiting is
     * applied at the next block instead (oldest first, the ring's order), so nothing is dropped for it. */
    if (w - r >= BR_EVENT_CAP - BR_NOTE_RING_SPARE) br_note_hurry = 1u;
    br_events[w & BR_EVENT_MASK] = event;
    br_event_timestamp[w & BR_EVENT_MASK] = timestamp;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    br_event_generation[w & BR_EVENT_MASK] = br_midi_clock_generation;
#endif
    RING_PUBLISH();
    br_event_write = w + 1u;
}

static void br_enqueue(uint32_t event) { br_enqueue_timed(event, 0u); }

/* ---- played-note timing: a note played at tick t sounds in the first block that starts at or after
 * t + BR_NOTE_DELAY_MS, however long the foreground took to get to it (up to that delay). The audio
 * interrupt reports each half's start tick (br_engine_note_clock); each block's start tick follows from
 * the frames rendered since. Events keep their order: a note that is not due holds everything after it. */
BR_COLD_SIZE BR_AUDIO_API void br_engine_note_arrival(uint32_t tick)
{
    uint32_t due = tick + BR_NOTE_DELAY_TICKS;
    br_note_due_next = due ? due : 1u;
}
BR_COLD_SIZE BR_AUDIO_API void br_engine_note_arrival_end(void) { br_note_due_next = 0u; }
/* Called by the audio interrupt with each half's start tick. Interrupt latency only delays an observation,
 * so the edge follows the earliest observations and drifts slowly toward later ones; a large jump (a
 * skipped or late half) resynchronizes. */
BR_COLD_SIZE BR_AUDIO_API void br_engine_note_clock(uint32_t tick)
{
    uint32_t predicted = br_note_half_tick + BR_NOTE_FRAMES_TICKS(FM1_AUDIO_HALF_FRAMES);
    int32_t late = (int32_t)(tick - predicted);
    if (!br_note_clock_valid || late < 0 || late > (int32_t)BR_NOTE_FRAMES_TICKS(FM1_AUDIO_HALF_FRAMES / 4u))
        predicted = tick;
    else predicted += (uint32_t)(late >> 4);
    br_note_half_tick = predicted;
    br_note_frames = 0u;
    br_note_clock_valid = 1u;
}
/* 1: the event at ring index i is a played note that is not due in this block. */
BR_COLD_SIZE static uint32_t br_note_waits(uint32_t i)
{
    uint32_t due = br_event_timestamp[i];
    int32_t ahead;
    if (!due || !br_note_clock_valid || br_note_hurry || br_panic_parts || br_midi_transport_overflow)
        return 0u;
    ahead = (int32_t)(due - br_note_block_tick);
    /* Never further ahead than the delay plus a margin: a stale stamp (timer wrap) plays at once. */
    return ahead > 0 && ahead <= (int32_t)(BR_NOTE_DELAY_TICKS + BR_NOTE_FRAMES_TICKS(2u * BR_BLOCK));
}

/* A hit on a kit lane whose level is zero (muted, excluded by solo, or turned to 0) makes no sound, but the part's amplitude envelope
 * and its modulation sources are shared by all four lanes: restarting them for it restarts the attack of the lanes that are
 * sounding (their tails dip and click). It must not touch them. 0 gives the old behaviour. */
#ifdef BR_KIT_ENV_HOLD_PROBE
static uint32_t br_kit_env_hold_probe;   /* host probe only (tests/probe_kit_release.c); compiled out otherwise */
#endif
static inline uint32_t br_kit_lane_silent(uint32_t p, uint32_t lane)
{
    return 1 && lane < BR_DRUM_LANES && !br_cached_lane[p][lane];
}

/* A kit hit and the part's amplitude envelope. The envelope is shared by the four lanes and multiplies the whole kit sum; each lane's own
 * voice shapes its hit. Restarting the attack on every hit (amp back to 0, a 32-sample ramp: a hole of about 0.7 ms) dips every lane that is
 * still sounding. A hit while the envelope is open (attack, decay or sustain) keeps its level and stage and only takes the hit's note (the
 * part still closes when the last hit's note is released) and velocity, and its gate timer where there is one. From OFF the envelope starts
 * as before; from release it opens again from where it is. 0 gives the old behaviour. */
#ifndef BR_KIT_ENV_NO_RESTART
#define BR_KIT_ENV_NO_RESTART 1
#endif
/* 1: a note-off does not release the kit part envelope (see br_release_note). 0: as before.
 * Off by default: the release on a key release is the drum track's own envelope release, a setting and a
 * modulation target (tests/test_mod_target_audio.c); with 1 it would do nothing on live play. */
#ifndef BR_KIT_ENV_NO_NOTE_OFF_RELEASE
#define BR_KIT_ENV_NO_NOTE_OFF_RELEASE 0
#endif
BR_POLY_COLD static void br_kit_env_hit(uint32_t p, uint32_t note, uint32_t velocity, const br_sound_t *s)
{
    br_env_t *e = &br_env[p];
    if (BR_KIT_ENV_NO_RESTART && e->stage != BR_ENV_OFF) {
        if (e->stage != BR_ENV_RELEASE) {
            e->note = note; e->velocity = br_bound(velocity, 127u);
            e->lpg_gate_remaining = s->amp_mode ? br_lpg_gate_samples(s->lpg_gate) : 0u;
            return;
        }
        br_env_start(p, note, velocity, s, 1u);
        return;
    }
    br_env_start(p, note, velocity, s, 0u);
}
#ifdef BR_KIT_ENV_HOLD_PROBE
/* host probe only: the same hit, then the part envelope forced fully open (no attack ramp) */
BR_POLY_COLD static void br_kit_env_hit_probe(uint32_t p, uint32_t note, uint32_t velocity, const br_sound_t *s)
{
    br_kit_env_hit(p, note, velocity, s);
    if (br_kit_env_hold_probe == 2u) { br_env_t *e = &br_env[p]; e->stage = BR_ENV_SUSTAIN; e->amp = 32767u; e->pos = 32767u << 16; }
}
#define br_kit_env_hit br_kit_env_hit_probe
#endif

BR_POLY_COLD static void br_start_note_now(uint32_t p, uint32_t note, uint32_t velocity, uint32_t slide)
{
    br_sound_t *s = &br_effective_sound[p];
    uint32_t silent_lane = br_is_kit(s->preset) && br_kit_lane_silent(p, br_drum_lane(note));
    if (!silent_lane) br_mod_note_on(&br_mod_state[p], &br_cached_mod[p], note, velocity);
    if (br_is_kit(s->preset)) {
        uint32_t lane = br_drum_lane(note);
        if (lane < BR_DRUM_LANES) br_seq_lane_gate_frames[p][lane] = 0u;
        if (!silent_lane) br_kit_env_hit(p, note, velocity, s);
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (s->preset == BR_KIT_PLAITS) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            uint32_t lane = br_drum_lane(note);
            if (lane < BR_DRUM_LANES)
                plaits_kit_note_on_mask(br_plaits_kit_lane_state(p, lane),
                    note, velocity, 1u << lane);
#else
            plaits_kit_note_on_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_A), note, velocity, BR_KIT_LANES_A);
            plaits_kit_note_on_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_B), note, velocity, BR_KIT_LANES_B);
#endif
        }
#endif
        return;
    }

    if (br_env[p].stage == BR_ENV_OFF) br_mono_lpg[p] = 0;
    br_env_start(p, note, velocity, s, 1u);
    int32_t pitch = (int32_t)br_map_pitch_q7(p, note);
    if (pitch < 0) pitch = 0;
    if (pitch > 16383) pitch = 16383;
    br_glide_note(&br_mono_glide[p], (uint32_t)pitch, s->portamento, s->glide_mode, slide, FM1_AUDIO_RATE_HZ);
    pitch = (br_glide_pitch(&br_mono_glide[p]) + 32768) >> 16;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (br_is_plaits(s->preset)) {
        br_plaits_gate_hold[p] = 0u;
        if (p < BR_SYNTH_PARTS) br_model_note[p] = 1u;   /* the note may take the track's new engine */
        plaits_note_on(br_dsp[p].plaits, s->preset - BR_FIRST_PLAITS,
            (uint32_t)pitch,
            (uint16_t)(br_scale_7bit_q15_exact(br_bound(s->timbre, 127u))),
            (uint16_t)(br_scale_7bit_q15_exact(br_bound(s->color, 127u))),
            (uint16_t)(br_scale_7bit_q15_exact(br_bound(s->plaits_harmonics, 127u))),
            (uint8_t)br_bound(velocity, 127u));
        return;
    }
#endif
    /* Invalid legacy mono IDs are normalized before event dispatch. */
}

/* Cold synth voices cost about 28-30k ticks each in their first half. Three
 * together can overrun the 139k budget. Reserve one cold start per half,
 * grouping kit lanes together. Warm starts play immediately. After all events
 * are known, br_try_cold_pair can bring one eligible synth start forward. */
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
typedef struct { uint32_t due; uint8_t note, velocity, slide, valid; } br_deferred_start_t;
static br_deferred_start_t br_deferred_start[BR_SYNTH_PARTS];
static uint32_t br_start_half, br_start_next_free;
#ifndef BR_COLD_SYNTH_PAIR
#define BR_COLD_SYNTH_PAIR 1
#endif
#if BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE
enum { BR_PAIR_EMPTY = 255u, BR_PAIR_BLOCKED = 254u };
static uint8_t br_pair_first;
#endif
/* The kit takes part in the same one-cold-start-per-half rule. Measured on the unit: three synths and four
 * drum lanes all starting from silence reached 97.8 % of a half, against 82.6 % for the three synths alone.
 * A cold kit start claims one half like a cold synth voice; every kit note that arrives for the same start
 * joins it, so lanes that hit together still sound together. */
#define BR_DEFERRED_KIT_NOTES 8u
static br_deferred_start_t br_deferred_kit[BR_DEFERRED_KIT_NOTES];
static uint32_t br_kit_start_at, br_kit_start_open;

BR_COLD_SIZE static void br_deferred_start_flush(uint32_t p)
{
    if (p < BR_SYNTH_PARTS && br_deferred_start[p].valid) {
        br_deferred_start_t d = br_deferred_start[p];
        br_deferred_start[p].valid = 0u;
        br_start_note_now(p, d.note, d.velocity, d.slide);
    }
    if (p == BR_DRUM_PART) {
        uint32_t i;
        for (i = 0u; i < BR_DEFERRED_KIT_NOTES; ++i) if (br_deferred_kit[i].valid) {
            br_deferred_start_t d = br_deferred_kit[i];
            br_deferred_kit[i].valid = 0u;
            br_start_note_now(p, d.note, d.velocity, d.slide);
        }
    }
}

BR_COLD_SIZE static void br_deferred_start_drop(uint32_t p)
{
    if (p < BR_SYNTH_PARTS) br_deferred_start[p].valid = 0u;
    if (p == BR_DRUM_PART) { memset(br_deferred_kit, 0, sizeof br_deferred_kit); br_kit_start_open = 0u; }
}

BR_COLD_SIZE static void br_deferred_start_reset(void)
{
    memset(br_deferred_start, 0, sizeof br_deferred_start);
    memset(br_deferred_kit, 0, sizeof br_deferred_kit);
    br_kit_start_at = br_kit_start_open = 0u;
    br_start_half = br_start_next_free = 0u;
}

/* Called once per block, before events are applied. */
BR_POLY_COLD static void br_deferred_starts_run(void)
{
    uint32_t p;
    ++br_start_half;
#if BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE
    /* Never change a reservation carried across a block boundary. */
    br_pair_first = (int32_t)(br_start_next_free - br_start_half) > 0 ? BR_PAIR_BLOCKED : BR_PAIR_EMPTY;
#endif
    for (p = 0u; p < BR_SYNTH_PARTS; ++p)
        if (br_deferred_start[p].valid &&
            (int32_t)(br_start_half - br_deferred_start[p].due) >= 0)
            br_deferred_start_flush(p);
    if (br_kit_start_open) {
        /* In its own half the planned start plays, and later notes that half still join it. */
        if ((int32_t)(br_start_half - br_kit_start_at) >= 0) br_deferred_start_flush(BR_DRUM_PART);
        if ((int32_t)(br_start_half - br_kit_start_at) > 0) br_kit_start_open = 0u;
    }
}

BR_POLY_COLD static void br_start_note(uint32_t p, uint32_t note, uint32_t velocity, uint32_t slide)
{
    if (p < BR_SYNTH_PARTS && br_is_plaits(br_effective_sound[p].preset) &&
        (0 ||
         (br_env[p].stage == BR_ENV_OFF && plaits_quiet_long(br_dsp[p].plaits)))) {
        /* cold = today's window (plaits_quiet_long), not the shorter warm-keep table window */
        uint32_t at = br_start_next_free;
        if ((int32_t)(at - br_start_half) < 0) at = br_start_half;
        br_start_next_free = at + 1u;
        if (at != br_start_half) {
            br_deferred_start_flush(p);          /* keep order: older start first */
            br_deferred_start[p].due = at;
            br_deferred_start[p].note = (uint8_t)note;
            br_deferred_start[p].velocity = (uint8_t)velocity;
            br_deferred_start[p].slide = (uint8_t)slide;
            br_deferred_start[p].valid = 1u;
            return;
        }
#if BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE
        if (br_pair_first == BR_PAIR_EMPTY) br_pair_first = (uint8_t)p;
    } else {
        br_pair_first = BR_PAIR_BLOCKED;   /* warm start or kit */
#endif
    }
    if (p == BR_DRUM_PART && (br_kit_start_open || br_quiet_part[p])) {
        uint32_t at, i;
        if (br_kit_start_open) at = br_kit_start_at;       /* join the kit start already planned */
        else {
            at = br_start_next_free;
            if ((int32_t)(at - br_start_half) < 0) at = br_start_half;
            br_start_next_free = at + 1u;
            br_kit_start_at = at; br_kit_start_open = 1u;
        }
        if (at != br_start_half) {
            for (i = 0u; i < BR_DEFERRED_KIT_NOTES; ++i) if (!br_deferred_kit[i].valid) {
                br_deferred_kit[i].due = at;
                br_deferred_kit[i].note = (uint8_t)note;
                br_deferred_kit[i].velocity = (uint8_t)velocity;
                br_deferred_kit[i].slide = (uint8_t)slide;
                br_deferred_kit[i].valid = 1u;
                return;
            }
            br_deferred_start_flush(p);          /* queue full: start what is waiting, then this one */
        }
        br_start_note_now(p, note, velocity, slide);
        return;
    }
    br_deferred_start_flush(p);
    br_start_note_now(p, note, velocity, slide);
}
/* Parts with a start staggered to a later half still waiting (a note's end waits for its start). */
BR_COLD_SIZE static uint32_t br_note_starts_pending(void)
{
    uint32_t p, mask = 0u;
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) mask |= (uint32_t)br_deferred_start[p].valid << p;
    if (br_kit_start_open) mask |= 1u << BR_DRUM_PART;
    return mask;
}
#else
#define br_note_starts_pending() 0u
#define br_deferred_start_flush(p) ((void)(p))
#define br_deferred_start_drop(p) ((void)(p))
#define br_deferred_start_reset() ((void)0)
#define br_deferred_starts_run() ((void)0)
static void br_start_note(uint32_t p, uint32_t note, uint32_t velocity, uint32_t slide)
{
    br_start_note_now(p, note, velocity, slide);
}
#endif

#if BR_CHORD_VOICE
BR_AUDIO_API uint32_t br_fx_delay_free(uint32_t p);                          /* instrument_fx.c */
BR_AUDIO_API uint8_t *br_fx_delay_lend(uint32_t p, uint32_t in_use);
BR_AUDIO_API void br_fx_delay_unlend(uint32_t p);
static void br_chord_voice_drop_all(void);
static uint32_t br_chord_voice_sounding(void);
static void br_chord_voice_step(uint32_t p, uint32_t word, uint32_t velocity);
static void br_chord_voice_release(uint32_t p, uint32_t note);
static void br_chord_voice_init(void);
static uint32_t br_chord_live_held(uint32_t p, uint32_t note);
static uint32_t br_chord_live_on(uint32_t p, uint32_t note, uint32_t velocity);
/* Counts rebuilds of each synth track's Plaits state (its whole slot is rewritten): a chord voice using
 * memory that track lent stops before its next render (br_chord_voice_audit). */
static uint32_t br_dsp_generation[BR_SYNTH_PARTS];
#endif
BR_POLY_COLD static void br_release_note(uint32_t p, uint32_t note)
{
    br_env_t *e = &br_env[p];
#if BR_CHORD_VOICE
    br_chord_voice_release(p, note < 128u ? note : 256u);
#endif
    br_deferred_start_flush(p);
    if (br_is_kit(br_cached_sound[p].preset)) {
        /* Each kit lane has its own gate, independent of the most recent
         * note used by the shared modulation envelope. */
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (br_cached_sound[p].preset == BR_KIT_PLAITS)
        {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            if (note >= 128u) {
                uint32_t lane;
                for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                    plaits_kit_note_off_mask(br_plaits_kit_lane_state(p, lane),
                        note, 1u << lane);
            } else {
                uint32_t lane = br_drum_lane(note);
                if (lane < BR_DRUM_LANES)
                    plaits_kit_note_off_mask(br_plaits_kit_lane_state(p, lane),
                        note, 1u << lane);
            }
#else
            plaits_kit_note_off_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_A), note, BR_KIT_LANES_A);
            plaits_kit_note_off_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_B), note, BR_KIT_LANES_B);
#endif
        }
#endif
        if (note >= 128u || note == br_mod_state[p].note) {
            br_mod_note_off(&br_mod_state[p]);
#ifdef BR_KIT_ENV_HOLD_PROBE
            if (br_kit_env_hold_probe) return;   /* host probe only: the part envelope stays open */
#endif
#if BR_KIT_ENV_NO_NOTE_OFF_RELEASE
            /* An ordinary note-off must not fade the kit: the part envelope multiplies every lane, and the last-struck note's
             * release would cut the tails of the lanes still ringing (a kick tapped short lost half its tail). The envelope
             * closes by itself once every lane is quiet (end of the post stage); all-notes-off and stop still release it. */
            if (note < 128u) return;
#endif
            if (e->stage != BR_ENV_OFF && (note >= 128u || e->note == note)) {
                e->stage = BR_ENV_RELEASE; e->release_start = e->amp;
            }
        }
        return;
    }

#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (br_is_plaits(br_cached_sound[p].preset)) {
        if (note >= 128u || note == br_env[p].note) {
            /* Raw MIDI identity is checked here, before pitch mapping. */
            /* by the engine the voice plays, which under MODEL modulation is not the track's saved one */
            if (br_is_plaits(br_voice_preset(p)) && BR_PLAITS_GATE_FOLLOWS_ENV(br_voice_preset(p) - BR_FIRST_PLAITS) &&
                br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE)
                br_plaits_gate_hold[p] = 1u;
            else plaits_note_off(br_dsp[p].plaits, 128u);
            br_mod_note_off(&br_mod_state[p]);
            if (br_env[p].stage != BR_ENV_OFF && br_env[p].stage != BR_ENV_RELEASE) {
                br_env[p].stage = BR_ENV_RELEASE;
                br_env[p].release_start = br_env[p].amp;
            }
        }
        return;
    }
#endif
    if (e->stage == BR_ENV_OFF || e->stage == BR_ENV_RELEASE || (note < 128u && e->note != note)) return;
    br_mod_note_off(&br_mod_state[p]);
    e->stage = BR_ENV_RELEASE;
    e->release_start = e->amp;
}

/* Live keyboard and MIDI notes, newest last, independently for each synth.
 * Sequencer and arpeggiator notes bypass this stack. A count handles the
 * same pitch held by more than one input. This state is never serialized. */
typedef struct { uint8_t note, velocity, count; } br_live_note_t;
static br_live_note_t br_live_notes[BR_SYNTH_PARTS][128];
static uint8_t br_live_count[BR_SYNTH_PARTS];
/* MPE (midi_mpe.h): the MIDI channel of the played note being started (0: a key, the sequencer), and of the
 * note each track's own voice plays. A voice reads its channel's bend, pressure and slide every block. */
static uint8_t br_live_channel, br_mpe_track_channel[BR_SYNTH_PARTS];

BR_POLY_COLD static void br_live_note_on(uint32_t p, uint32_t note, uint32_t velocity)
{
    br_live_note_t *notes = br_live_notes[p], entry;
    uint32_t i, n = br_live_count[p], overlapping = br_live_count[p] != 0u;
    for (i = 0u; i < n && notes[i].note != note; ++i) {}
#if BR_CHORD_VOICE
    /* POLY track: a new pitch while the track's own voice holds another note goes to a chord voice
     * (velocity bit 7 marks it); the track's voice keeps its note. While the sequencer plays this track its
     * voice is the sequence's, so every held pitch asks for a chord voice (owner, 5 Dec 2026). */
    if (i == n || (notes[i].velocity & 0x80u)) {
        /* A stolen or shed voice leaves the key held until its note-off.
         * A second input can sound that pitch again if the voice is gone. */
        if (i < n && br_chord_live_held(p, note)) {
            if (notes[i].count < 255u) ++notes[i].count;
            return;
        }
        uint32_t own = 0u;
        for (uint32_t j = 0u; j < n; ++j) own |= !(notes[j].velocity & 0x80u);
        overlapping = own;                              /* only a note the track's voice holds makes it legato */
        if ((own || (br_playing && (br_seq_sounded & (1u << p)))) && br_chord_live_on(p, note, velocity))
            velocity |= 0x80u;
    }
#endif
    entry.note = (uint8_t)note; entry.velocity = (uint8_t)velocity;
    entry.count = 1u;
    if (i < n) {
        entry.count = (uint8_t)br_bound(notes[i].count + 1u, 255u);
        memmove(&notes[i], &notes[i + 1u], (n - i - 1u) * sizeof *notes);
        --n;
    }
    notes[n++] = entry;
    br_live_count[p] = (uint8_t)n;
#if BR_CHORD_VOICE
    if (velocity & 0x80u) return;
#endif
    br_mpe_track_channel[p] = br_live_channel;
    br_start_note(p, note, velocity, overlapping);
}

BR_POLY_COLD static void br_live_note_off(uint32_t p, uint32_t note)
{
    br_live_note_t *notes = br_live_notes[p];
    uint32_t i, n = br_live_count[p];
    for (i = 0u; i < n && notes[i].note != note; ++i) {}
    if (i == n) { br_release_note(p, note); return; }
    if (notes[i].count > 1u) { --notes[i].count; return; }
#if BR_CHORD_VOICE
    uint32_t chord = notes[i].velocity & 0x80u;
#endif
    memmove(&notes[i], &notes[i + 1u], (n - i - 1u) * sizeof *notes);
    br_live_count[p] = (uint8_t)--n;
#if BR_CHORD_VOICE
    if (chord) {                                        /* a note on a chord voice ends alone */
        br_chord_voice_release(p, 0x80u | note);
        return;
    }
    /* Only notes assigned to the track's own voice belong in its stack.
     * A failed chord request may have displaced an older held note. */
    while (n && (notes[n - 1u].velocity & 0x80u)) --n;
#endif
    br_deferred_start_flush(p);
    if (n && i >= n) br_start_note(p, notes[n - 1u].note, notes[n - 1u].velocity, 1u);
    else br_release_note(p, note);
}

/* MIDI output of what the sequencer and the arp play, on each track's own
 * channel (OFF sends nothing), with the MIDI clock and transport. Notes that
 * arrive over MIDI are never echoed. The events of one block are kept in
 * time order and handed to the timed output ring when the block's sequencing
 * is done; what the ring cannot take waits here for the next block.
 *
 * A note-on that went out always gets its note-off. When there is no room, a
 * note-on, a drum hit or a clock pulse is left out and counted; a note-off is
 * owed instead and offered again at every block, and its track sends no new
 * note until it has gone. */
#if BR_MIDI_SEQ_OUT
#define BR_MIDI_OUT_BLOCK_EVENTS 48u              /* a chord on every synth track, its note-offs, the kit and the clock */
#define BR_MIDI_OUT_KEEP_FREE 8u                  /* places only a note-off or STOP may take */
#define BR_MIDI_OUT_TICKS_Q8 FM1_MIDI_OUT_TICKS_PER_FRAME_Q8(24000000u, FS)
/* Every event is due one block after its place in the block being rendered. The events reach the ring
 * only when the block is done, up to a block after its render began: without the lead the early ones
 * would be overdue already and go out bunched. The USB side sends what is due every 0.5 ms, also while
 * the next block is being rendered (midi_out_service in usb.c). */
#define BR_MIDI_OUT_LEAD_TICKS fm1_midi_out_frame_ticks(BR_BLOCK, BR_MIDI_OUT_TICKS_Q8)
enum { BR_MIDI_OUT_SEQ, BR_MIDI_OUT_ARP, BR_MIDI_OUT_SOURCES };
static fm1_midi_out_event_t br_midi_out_block[BR_MIDI_OUT_BLOCK_EVENTS];
static uint32_t br_midi_out_block_count;
static uint32_t br_midi_out_frame;                 /* frame of the block the sequencer has reached */
static uint32_t br_midi_out_dropped;               /* note-ons, drum hits and clock pulses left out */
/* The notes each source has sounding on a track (a sequencer chord step has up to four), note + 1, 0 = none. */
static uint8_t br_midi_out_note[BR_MIDI_OUT_SOURCES][BR_SYNTH_PARTS][BR_STEP_CHORD_NOTES];
static uint8_t br_midi_out_channel[BR_MIDI_OUT_SOURCES][BR_SYNTH_PARTS];
static uint32_t br_midi_out_owed;                  /* bit per entry of br_midi_out_note whose note-off is still to go */
_Static_assert(BR_MIDI_OUT_SOURCES * BR_SYNTH_PARTS * BR_STEP_CHORD_NOTES <= 32u, "one owed bit per held MIDI note");
static uint32_t br_clock_out_phase;                /* frames * 24 since the last pulse */
static uint8_t br_clock_out_running;               /* the other gear was told START */
#define BR_MIDI_OUT_AT(frame) (br_midi_out_frame = (frame))

static uint32_t br_midi_out_room(uint32_t keep_free)
{
    uint32_t room = BR_MIDI_OUT_BLOCK_EVENTS - br_midi_out_block_count;
    return room > keep_free ? room - keep_free : 0u;
}

/* Returns 0 when the list is full. */
BR_POLY_COLD static uint32_t br_midi_out_add_at(uint32_t packet, uint32_t frame, uint32_t keep_free)
{
    uint32_t i = br_midi_out_block_count;
    uint32_t due = br_midi_out_schedule.block_tick + BR_MIDI_OUT_LEAD_TICKS +
        fm1_midi_out_frame_ticks(br_midi_out_schedule.block_frames + frame, BR_MIDI_OUT_TICKS_Q8);
    if (!br_midi_out_room(keep_free)) return 0u;
    for (; i && (int32_t)(br_midi_out_block[i - 1u].due - due) > 0; --i)
        br_midi_out_block[i] = br_midi_out_block[i - 1u];
    br_midi_out_block[i].packet = packet;
    br_midi_out_block[i].due = due;
    ++br_midi_out_block_count;
    return 1u;
}

static void br_midi_out_note_off(uint32_t source, uint32_t p)
{
    if (p >= BR_SYNTH_PARTS) return;
    for (uint32_t i = 0u; i < BR_STEP_CHORD_NOTES; ++i) {
        uint8_t *held = &br_midi_out_note[source][p][i];
        uint32_t bit = 1u << ((source * BR_SYNTH_PARTS + p) * BR_STEP_CHORD_NOTES + i);
        if (!*held) continue;
        if (br_midi_out_add_at(fm1_midi_out_note_packet(br_midi_out_channel[source][p], *held - 1u, 0u),
                               br_midi_out_frame, 0u)) {
            *held = 0u;
            br_midi_out_owed &= ~bit;
        } else br_midi_out_owed |= bit;
    }
}

/* Start of a block: the note-offs that found no room before. */
BR_POLY_COLD static void br_midi_out_settle(void)
{
    if (!br_midi_out_owed) return;
    for (uint32_t source = 0u; source < BR_MIDI_OUT_SOURCES; ++source)
        for (uint32_t p = 0u; p < BR_SYNTH_PARTS; ++p)
            if (br_midi_out_owed >> ((source * BR_SYNTH_PARTS + p) * BR_STEP_CHORD_NOTES) & ((1u << BR_STEP_CHORD_NOTES) - 1u))
                br_midi_out_note_off(source, p);
}

/* The engine is rebuilt (SAVE, LOAD, the silencing): the sequencer and the arpeggiator forget what they
 * sounded, so every note still held on the other gear is owed its note-off. The next block sends them. */
static void br_midi_out_owe_all(void)
{
    for (uint32_t source = 0u; source < BR_MIDI_OUT_SOURCES; ++source)
        for (uint32_t p = 0u; p < BR_SYNTH_PARTS; ++p)
            for (uint32_t i = 0u; i < BR_STEP_CHORD_NOTES; ++i)
                if (br_midi_out_note[source][p][i])
                    br_midi_out_owed |= 1u << ((source * BR_SYNTH_PARTS + p) * BR_STEP_CHORD_NOTES + i);
}

/* Track p's source plays notes[0..count): what it held before is let go first. */
static void br_midi_out_notes_on(uint32_t source, uint32_t p, const uint8_t *notes, uint32_t count, uint32_t velocity)
{
    uint32_t channel, i, held = 0u;
    if (p >= BR_SYNTH_PARTS) return;
    br_midi_out_note_off(source, p);
    channel = br_midi_channels[p];
    if (!channel) return;
    for (i = 0u; i < BR_STEP_CHORD_NOTES; ++i)
        if (br_midi_out_note[source][p][i]) { ++br_midi_out_dropped; return; }   /* a note-off is still owed */
    if (!velocity) velocity = 1u;
    for (i = 0u; i < count && held < BR_STEP_CHORD_NOTES; ++i) {
        if (notes[i] > 127u) continue;
        if (!br_midi_out_add_at(fm1_midi_out_note_packet(channel, notes[i], velocity), br_midi_out_frame,
                                BR_MIDI_OUT_KEEP_FREE)) { ++br_midi_out_dropped; continue; }
        br_midi_out_note[source][p][held++] = (uint8_t)(notes[i] + 1u);
    }
    br_midi_out_channel[source][p] = (uint8_t)channel;
}

static void br_midi_out_note_on(uint32_t source, uint32_t p, uint32_t note, uint32_t velocity)
{
    uint8_t one = (uint8_t)(note > 127u ? 255u : note);
    br_midi_out_notes_on(source, p, &one, 1u, velocity);
}

/* A sequencer step on track p: all its notes, a chord step's too, whether or not the instrument found
 * voices for the chord's other notes. */
static void br_midi_out_step_on(uint32_t p, uint32_t word, uint32_t velocity)
{
    uint8_t notes[BR_STEP_CHORD_NOTES];
    br_midi_out_notes_on(BR_MIDI_OUT_SEQ, p, notes, br_chord_word_notes(word, notes), velocity);
}

/* A drum hit has no length of its own: its note-off follows at once. */
static void br_midi_out_kit_hit(uint32_t lane, uint32_t velocity)
{
    uint32_t channel = lane < BR_DRUM_LANES ? br_midi_channels[BR_SYNTH_PARTS + lane] : 0u;
    uint32_t note;
    if (!channel) return;
    if (br_midi_out_room(BR_MIDI_OUT_KEEP_FREE) < 2u) { ++br_midi_out_dropped; return; }
    note = br_drum_lane_note(lane);
    if (!velocity) velocity = 1u;
    (void)br_midi_out_add_at(fm1_midi_out_note_packet(channel, note, velocity), br_midi_out_frame, 0u);
    (void)br_midi_out_add_at(fm1_midi_out_note_packet(channel, note, 0u), br_midi_out_frame, 0u);
}

/* The clock master: 24 pulses a beat at the internal tempo, sent while
 * stopped too so the other gear knows the tempo before START. START goes out
 * with its downbeat pulse as the sequencer starts, STOP as it stops or as
 * the clock output is turned off. Never while following an external clock. */
BR_POLY_COLD static void br_midi_out_clock(uint32_t n)
{
    uint32_t quarter = br_tempo_quarter_frames(), frame = 0u, left = n;
    br_midi_out_settle();
    if (!br_midi_clock_out || br_midi_clock_enabled) {
        if (br_clock_out_running && br_midi_out_add_at(fm1_midi_out_realtime_packet(0xFCu), 0u, 0u))
            br_clock_out_running = 0u;
        br_clock_out_phase = 0u;
        return;
    }
    if (br_playing && !br_clock_out_running) {
        if (br_midi_out_room(BR_MIDI_OUT_KEEP_FREE) >= 2u) {      /* START and its pulse go together */
            (void)br_midi_out_add_at(fm1_midi_out_realtime_packet(0xFAu), 0u, 0u);
            (void)br_midi_out_add_at(fm1_midi_out_realtime_packet(0xF8u), 0u, 0u);
            br_clock_out_phase = 0u;
            br_clock_out_running = 1u;
        }
    } else if (!br_playing && br_clock_out_running) {
        if (br_midi_out_add_at(fm1_midi_out_realtime_packet(0xFCu), 0u, 0u)) br_clock_out_running = 0u;
    }
    for (;;) {
        /* A faster tempo can leave the phase past the new, shorter beat. */
        uint32_t need = br_clock_out_phase >= quarter ? 0u :
            (quarter - br_clock_out_phase + 23u) / 24u;
        if (need > left) { br_clock_out_phase += left * 24u; break; }
        frame += need; left -= need;
        br_clock_out_phase = need ? br_clock_out_phase + need * 24u - quarter : 0u;
        if (!br_midi_out_add_at(fm1_midi_out_realtime_packet(0xF8u), frame, BR_MIDI_OUT_KEEP_FREE))
            ++br_midi_out_dropped;
    }
}

/* End of a block: its events go to the ring in time order. What the ring has no room for stays at the
 * front of the list, so nothing overtakes it. */
BR_POLY_COLD static void br_midi_out_flush(uint32_t n)
{
    uint32_t i, sent = 0u;
    while (sent < br_midi_out_block_count &&
           fm1_midi_out_push(&br_midi_out_schedule, br_midi_out_block[sent].packet, br_midi_out_block[sent].due))
        ++sent;
    for (i = sent; i < br_midi_out_block_count; ++i) br_midi_out_block[i - sent] = br_midi_out_block[i];
    br_midi_out_block_count -= sent;
    br_midi_out_frame = 0u;
    br_midi_out_schedule.block_frames += n;
}
#else
#define BR_MIDI_OUT_AT(frame) ((void)0)
#define br_midi_out_note_off(source, p) ((void)(p))
#define br_midi_out_owe_all() ((void)0)
#define br_midi_out_note_on(source, p, note, velocity) ((void)0)
#define br_midi_out_step_on(p, word, velocity) ((void)0)
#define br_midi_out_kit_hit(lane, velocity) ((void)0)
#define br_midi_out_clock(n) ((void)0)
#define br_midi_out_flush(n) ((void)0)
#endif

BR_POLY_COLD static void br_stop_part(uint32_t p)
{
    br_midi_out_note_off(BR_MIDI_OUT_SEQ, p);
    br_midi_out_note_off(BR_MIDI_OUT_ARP, p);
    br_deferred_start_drop(p);
#if BR_CHORD_VOICE
    br_chord_voice_release(p, 256u);
#endif
    if (p < BR_SYNTH_PARTS) br_live_count[p] = 0u;
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    br_audio_fixed8_foreground_invalidate();
#endif
    if (br_mode[p] == 4u) {
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (br_mode[p] == 4u) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            uint32_t lane;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                plaits_kit_all_off_mask(br_plaits_kit_lane_state(p, lane),
                                        1u << lane);
#else
            plaits_kit_all_off_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_A), BR_KIT_LANES_A);
            plaits_kit_all_off_mask(br_plaits_kit_pair_state(p, BR_KIT_LANES_B), BR_KIT_LANES_B);
#endif
        }
#endif
#ifdef BR_KIT_ENV_HOLD_PROBE
        if (!br_kit_env_hold_probe)   /* host probe only: the part envelope stays open */
#endif
        if (br_env[p].stage != BR_ENV_OFF) {
            br_env[p].stage = BR_ENV_RELEASE;
            br_env[p].release_start = br_env[p].amp;
        }
    }

#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    else if (br_mode[p] == 3u) {
        plaits_all_off(br_dsp[p].plaits);
        br_plaits_gate_hold[p] = 0u;
        if (br_env[p].stage != BR_ENV_OFF) {
            br_env[p].stage = BR_ENV_RELEASE;
            br_env[p].release_start = br_env[p].amp;
        }
    }
#endif
    else br_release_note(p, 128u);
    br_mod_note_off(&br_mod_state[p]);
    br_seq_note[p] = 255u;
    br_seq_tie[p] = 0;
    br_seq_gate_frames[p] = 0;
    br_seq_deferred_off[p] = 0u;
    br_seq_frames[p] = 0u;
    br_seq_started[p] = 0u;
    br_micro_active[p] = 0u;
    if (p == BR_DRUM_PART) memset(br_retrig, 0, sizeof br_retrig);
    for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
        br_seq_lane_gate_frames[p][lane] = 0u;
}

/* Release sounding voices on MIDI Stop, but keep the exact sequencer
 * deadlines and pending events frozen until Continue. */
BR_POLY_COLD static void br_midi_pause_part(uint32_t p)
{
    uint32_t frames = br_seq_frames[p], gate = br_seq_gate_frames[p];
    uint32_t lane_gates[BR_DRUM_LANES];
    uint8_t note = br_seq_note[p], tie = br_seq_tie[p];
    uint8_t deferred = br_seq_deferred_off[p], started = br_seq_started[p];
    uint8_t micro = br_micro_active[p];
    br_retrig_t retrig[BR_DRUM_LANES];
    memcpy(lane_gates, br_seq_lane_gate_frames[p], sizeof lane_gates);
    if (p == BR_DRUM_PART) memcpy(retrig, br_retrig, sizeof retrig);
    if (p < BR_SYNTH_PARTS) {
        br_midi_paused_velocity[p] = br_env[p].velocity;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (br_deferred_start[p].valid && br_deferred_start[p].note == note)
            br_midi_paused_velocity[p] = br_deferred_start[p].velocity;
#endif
    }
    br_stop_part(p);
    br_seq_frames[p] = frames; br_seq_gate_frames[p] = gate;
    br_seq_note[p] = note; br_seq_tie[p] = tie;
    br_seq_deferred_off[p] = deferred; br_seq_started[p] = started;
    br_micro_active[p] = micro;   /* br_stop_part clears the mask only */
    memcpy(br_seq_lane_gate_frames[p], lane_gates, sizeof lane_gates);
    if (p == BR_DRUM_PART) memcpy(br_retrig, retrig, sizeof retrig);
}

BR_POLY_COLD static void br_transport_reset_position(void)
{
    uint32_t p;
    br_midi_paused = 0u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled) {
        /* MIDI Start begins the arpeggiator's note order afresh too. */
        br_arp_reset();
        for (p = 0u; p < BR_PARTS; ++p)
            fm1_mcs_start(&br_clock_experiment.track[p], br_clock_experiment.phase_q16);
        memset(br_clock_experiment.arp_ready, 0, sizeof br_clock_experiment.arp_ready);
        memset(br_clock_experiment.arp_start_armed, 1, sizeof br_clock_experiment.arp_start_armed);
        br_clock_experiment.arp_start_phase_q16 = br_clock_experiment.phase_q16;
    }
#endif
    memset(br_retrig, 0, sizeof br_retrig);
    br_seq_sounded = 0u;
    br_metro_frames = 0u;
    br_transport_phase = 0u;
    br_global_beat = 0u;
#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
    br_pattern_host_reset_clock();
#endif
    for (p = 0; p < BR_PARTS; ++p) {
        br_seq_frames[p] = br_seq_gate_frames[p] = 0; br_seq_carry[p] = 0u;
        br_seq_note[p] = 255u; br_seq_tie[p] = 0; br_seq_next[p] = 0;
        br_seq_deferred_off[p] = 0u;
        br_seq_started[p] = 0u;
        br_micro_active[p] = 0u;
        br_step_pos[p] = 0;
    }
    for (p = 0u; p < BR_SEQ_TRACKS; ++p) {
        br_seq_cycle[p] = 0u;
        br_seq_skip[p] = 0u;
        br_seq_prev_condition_valid[p] = 0u;
        br_seq_prev_condition_result[p] = 0u;
    }
    for (p = 0u; p < BR_DRUM_LANES; ++p)
        br_seq_lane_gate_frames[BR_DRUM_PART][p] = 0u;
}

BR_AUDIO_API uint32_t br_engine_paused_mutes(void)
{ return br_midi_paused ? br_song_live & 0x7Fu : 0u; }

/* A mute can change after the block's snapshot pass, just before a note
 * starts. Update the cached sound in that same block. */
BR_COLD_SIZE static void br_song_latch(uint32_t next)
{
    uint32_t old = br_song_live;
    br_song_take = 0u;
    if (next == old) return;
    br_song_live = next;
    if ((next ^ old) & 0x7Fu)
        for (uint32_t p = 0u; p < BR_PARTS; ++p) { br_cached_revision[p] = 0xFFFFFFFFu; br_snapshot(p); }
}

BR_POLY_COLD static void br_midi_apply_transport(uint32_t status)
{
    uint32_t p;
    /* Publish the effective transport until the next masked arranger pass.
     * A bare Continue only resumes if a paused position exists. */
    br_song_midi = status == 0xFCu ? 0u : (status == 0xFBu && br_midi_paused ? 0xFBu : 0xFAu);
    if (status == 0xFCu) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        /* During acquisition the follower itself keeps phase frozen.
         * Continue needs the position that the sequencer reached. */
        if (br_clock_experiment.pulse_tracks && !br_clock_experiment.follower.locked)
            br_clock_experiment.follower.phase_q16 = br_clock_experiment.phase_end_q16;
        br_clock_experiment.pulse_tracks = 0u;
#endif
        if (br_playing || br_transport_prev) {
            for (p = 0u; p < BR_PARTS; ++p) br_midi_pause_part(p);
            br_paused_song_mutes = br_song_live & 0x7Fu;
            br_midi_paused = 1u;
        }
        br_playing = br_transport_prev = 0u;
    } else if (status == 0xFBu) {
        if (br_midi_paused) {
            if (br_song_wait && br_paused_song_mutes) br_song_latch(br_paused_song_mutes);
            br_midi_paused = 0u;
            br_playing = br_transport_prev = 1u;
            for (p = 0u; p < BR_SYNTH_PARTS; ++p)
                if (br_seq_note[p] != 255u && br_seq_gate_frames[p] &&
                    !br_seq_deferred_off[p]) {
                    br_start_note(p, br_seq_note[p], br_midi_paused_velocity[p], 0u);
                    br_midi_out_note_on(BR_MIDI_OUT_SEQ, p, br_seq_note[p], br_midi_paused_velocity[p]);
                }
        } else if (!br_playing) {
            /* With no paused position, Continue starts at the beginning. */
            br_transport_reset_position();
            br_playing = br_transport_prev = 1u;
        }
    } else if (status == 0xFAu) {
        /* Stop already silenced the sequence. A restart discards its frozen
         * position below, but the notes played during the pause are live. */
        if (br_playing)
            for (p = 0u; p < BR_PARTS; ++p) br_stop_part(p);
        br_transport_reset_position();
        br_playing = br_transport_prev = 1u;
    }
}

#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
/* Single audio-owner writes: no per-block stores or atomic operations. */
static volatile uint32_t br_clock_fail_count[5];
static volatile uint32_t br_clock_last_failure;
/* Updated only when a mapped F8 is processed; audio-owned, sampled under IRQ mask. */
static volatile uint32_t br_clock_f8_processed, br_clock_f8_rejected, br_clock_f8_suspect;
static volatile uint32_t br_clock_interval_count, br_clock_interval_sum;
static volatile uint32_t br_clock_interval_last, br_clock_interval_min, br_clock_interval_max;
static uint64_t br_clock_prev_f8_frame;
static uint32_t br_clock_prev_f8_valid;
#endif
/* Why a followed clock stopped the transport, in every build (midi_clock_diag.h). Written by the audio owner
 * only, on a failure or a suspect pause, never per block; read whole by the foreground (0x60). In a section of
 * its own so that it joins no group of merged globals: the audio code's offsets to its other globals stay as
 * they were. */
#if defined(FM1_DEVICE) && FM1_DEVICE
#define BR_CLOCK_STOP_BSS __attribute__((section(".bss.clock_stop")))
#else
#define BR_CLOCK_STOP_BSS
#endif
static volatile uint32_t br_clock_stop_word BR_CLOCK_STOP_BSS;
BR_POLY_COLD static void br_clock_stop_note(uint32_t field)        /* one more in a 4-bit count that stays at 15 */
{
    uint32_t word = br_clock_stop_word, shift = 4u * field;
    if (((word >> shift) & 15u) != 15u) br_clock_stop_word = word + (1u << shift);
}
/* reason: BR_CLOCK_FAIL_* flags; an ANCHOR failure also says where it came from (BR_CLOCK_ANCHOR_AT). */
static void br_clock_record_failure(uint32_t reason)
{
    uint32_t i, word;
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    for (i = 0u; i < 5u; ++i)
        if (reason & (1u << i)) ++br_clock_fail_count[i];
    br_clock_last_failure = reason & 31u;
#endif
    for (i = 0u; i < 5u; ++i)
        if (reason & (1u << i)) br_clock_stop_note(i);
    word = (br_clock_stop_word & ~(31u << 24)) | ((reason & 31u) << 24);
    if (reason & BR_CLOCK_FAIL_ANCHOR) word = (word & ~(7u << 29)) | (BR_CLOCK_ANCHOR_FROM(reason) << 29);
    br_clock_stop_word = word;
}
static void br_clock_fail(uint32_t reason)
{
    br_clock_record_failure(reason);
    br_clock_experiment.enabled = 0u;
    br_clock_experiment.invalid = 1u;
    br_clock_experiment.follower.running = 0u;
    br_clock_experiment.follower.pending = 0u;
    br_clock_experiment.follower.have_tick = 0u;
    br_clock_experiment.follower.intervals = 0u;
    br_clock_experiment.follower.locked = 0u;
    br_clock_experiment.follower.probe_active = 0u;
    br_clock_experiment.follower.probe_intervals = 0u;
    br_clock_experiment.follower.multiple_run = 0u;
    br_clock_experiment.follower.window_have = 0u;
    br_clock_experiment.follower.window_intervals = 0u;
    br_clock_experiment.wait_transport = 0u;
    br_midi_clock_active = 0u;
    br_midi_apply_transport(0xFCu);
}

/* Runs on the audio owner. The producer's timestamp remains the follower
 * observation time even when processing it in a later writable block. */
BR_POLY_COLD static int br_clock_event(uint32_t status, uint32_t tick)
{
    uint64_t event_frame;
    uint32_t flags;
    if (!br_clock_experiment.anchor.valid ||
        !fm1_mct_map(&br_clock_experiment.anchor, tick, 48000000u, &event_frame)) {
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
        if (status == 0xF8u) { ++br_clock_f8_processed; ++br_clock_f8_rejected; }
        br_clock_prev_f8_valid = 0u;
#endif
        br_clock_fail(BR_CLOCK_FAIL_ANCHOR | BR_CLOCK_ANCHOR_AT(BR_CLOCK_ANCHOR_MAP)); return 1;
    }
    if (event_frame > br_clock_experiment.render_frame) return 0;
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    if (status == 0xF8u) {
        ++br_clock_f8_processed;
        if (br_clock_prev_f8_valid && event_frame >= br_clock_prev_f8_frame &&
            event_frame - br_clock_prev_f8_frame <= UINT32_MAX) {
            uint32_t interval = (uint32_t)(event_frame - br_clock_prev_f8_frame);
            if (!br_clock_interval_count || interval < br_clock_interval_min) br_clock_interval_min = interval;
            if (!br_clock_interval_count || interval > br_clock_interval_max) br_clock_interval_max = interval;
            br_clock_interval_last = interval;
            br_clock_interval_sum += interval;
            ++br_clock_interval_count;
        }
        br_clock_prev_f8_frame = event_frame; br_clock_prev_f8_valid = 1u;
    }
#endif
    if (status == 0xF2u || status == BR_CLOCK_SPP_ZERO) {
        /* A position message cues playback. Keep the tempo history. A zero
         * between Start/Continue and its first clock still cues step one.
         * A nonzero seek cancels the command until an explicit restart. */
        br_clock_experiment.song_position = status;
        if (status == 0xF2u) br_clock_record_failure(BR_CLOCK_FAIL_SPP);
        status = status == BR_CLOCK_SPP_ZERO && br_clock_experiment.follower.pending ? 0xFAu : 0xFCu;
    }
    if (status == 0xFBu && br_clock_experiment.song_position) {
        if (br_clock_experiment.song_position == 0xF2u) return 1;
        status = 0xFAu;
    }
    /* An idle follower has no advancing phase; rebase its event-time cursor
     * at the first new event after arbitrary silence, without a timer-wrap
     * limit or fabricating elapsed clock pulses. */
    if (!br_clock_experiment.follower.have_tick && !br_clock_experiment.follower.running &&
        !br_clock_experiment.follower.pending && event_frame > br_clock_experiment.follower.now)
        br_clock_experiment.follower.now = event_frame;
    flags = fm1_mc_event(&br_clock_experiment.follower, (uint8_t)status, event_frame);
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    if (status == 0xF8u) {
        if (flags & (FM1_MC_INVALID | FM1_MC_LOST | FM1_MC_REJECTED)) ++br_clock_f8_rejected;
        if (flags & FM1_MC_SUSPECT) ++br_clock_f8_suspect;
    }
#endif
    if (flags & (FM1_MC_INVALID | FM1_MC_LOST)) {
        br_clock_fail(((flags & FM1_MC_INVALID) ? BR_CLOCK_FAIL_INVALID : 0u) |
                      ((flags & FM1_MC_LOST) ? BR_CLOCK_FAIL_LOST : 0u)); return 1;
    }
    if ((flags & FM1_MC_SUSPECT) && br_playing) {
        br_clock_stop_note(BR_CLOCK_STOP_SUSPECT);
        br_clock_experiment.suspend_phase_q16 = br_clock_experiment.phase_end_q16;
        br_midi_apply_transport(0xFCu);
        br_clock_experiment.enabled = 0u;
        br_clock_experiment.suspect_pause = 1u;
    }
    if ((flags & FM1_MC_LOCKED) && br_clock_experiment.suspect_pause &&
        br_clock_experiment.follower.running) {
        uint64_t shift;
        if (br_clock_experiment.follower.phase_q16 < br_clock_experiment.suspend_phase_q16) {
            br_clock_fail(BR_CLOCK_FAIL_INVALID); return 1;
        }
        shift = br_clock_experiment.follower.phase_q16 - br_clock_experiment.suspend_phase_q16;
#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
        br_pattern_host_clock_shift(shift);
#endif
        for (uint32_t p = 0u; p < BR_PARTS; ++p) {
            if (UINT64_MAX - br_clock_experiment.track[p].target_phase_q16 < shift) {
                br_clock_fail(BR_CLOCK_FAIL_INVALID); return 1;
            }
            br_clock_experiment.track[p].target_phase_q16 += shift;
        }
        br_clock_experiment.suspect_pause = 0u;
        br_clock_experiment.enabled = 1u;
        br_midi_apply_transport(0xFBu);
    }
    if (flags & (FM1_MC_START | FM1_MC_CONTINUE)) {
        uint32_t command = (flags & FM1_MC_START) ? 0xFAu : 0xFBu;
        br_clock_experiment.song_position = 0u;
        br_clock_experiment.suspect_pause = 0u;
        br_clock_experiment.invalid = 0u;
        if (!br_clock_experiment.follower.locked) {
            /* Inspect the first pulse group after draining the queue. */
            br_clock_experiment.enabled = 0u;
            br_clock_experiment.wait_transport = command;
        } else {
            br_clock_experiment.pulse_tracks = 0u;
            br_clock_experiment.wait_transport = 0u;
            br_clock_experiment.enabled = 1u;
            if (command == 0xFAu) br_clock_experiment.phase_q16 = 0u;
            br_midi_apply_transport(command);
        }
    }
    if (flags & FM1_MC_STOP) {
        br_clock_experiment.suspect_pause = 0u;
        br_clock_experiment.wait_transport = 0u;
        br_midi_apply_transport(0xFCu);
    }
    return 1;
}
BR_POLY_COLD static void br_clock_project(void)
{
    fm1_midi_clock_t projected = br_clock_experiment.follower;
    uint32_t flags;
    if (!br_midi_clock_enabled || !br_clock_experiment.anchor.valid) return;
    /* An idle follower does not advance phase. Its last event may be older
     * than the projection span limit; rebase the copy without changing the
     * event-time cursor or hiding invalid spans while running/acquiring. */
    if (!projected.have_tick && !projected.pending && !projected.running &&
        br_clock_experiment.render_frame > projected.now &&
        br_clock_experiment.render_frame - projected.now > 0x00ffffffu)
        projected.now = br_clock_experiment.render_frame;
    flags = fm1_mc_advance(&projected, br_clock_experiment.render_frame);
    if (flags & (FM1_MC_INVALID | FM1_MC_LOST)) {
        /* Preserve the audible stop position while keeping the follower's
         * event-time cursor: later-delivered pulses can predate this horizon. */
        br_clock_experiment.follower.phase_q16 = projected.phase_q16;
        br_clock_experiment.follower.phase_remainder = 0u;
        br_clock_fail(((flags & FM1_MC_INVALID) ? BR_CLOCK_FAIL_INVALID : 0u) |
                      ((flags & FM1_MC_LOST) ? BR_CLOCK_FAIL_LOST : 0u)); return;
    }
    /* Use receipt time, not the future DMA write horizon, to wait out
     * the duplicate-pulse window. An ambiguous group waits for lock. */
    if (br_clock_experiment.wait_transport && (projected.locked ||
        (projected.acquisition_raw_intervals <= 1u && projected.window_packet == 1u &&
         projected.now > projected.acquisition_start_frame + br_clock_experiment.lead_frames + FM1_MC_GROUP_FRAMES(FS)))) {
        uint32_t command = br_clock_experiment.wait_transport;
        /* The second pulse can complete lock while we check the first.
         * Anchor the tracks, bar and arpeggio to the first pulse even then. */
        uint32_t first = projected.acquisition_raw_intervals <= 1u;
        br_clock_experiment.wait_transport = 0u;
        br_clock_experiment.pulse_tracks = first ? (1u << BR_PARTS) - 1u : 0u;
        br_clock_experiment.phase_q16 = br_clock_experiment.phase_end_q16 =
            first ? projected.acquisition_origin_q16 : projected.phase_q16;
        br_clock_experiment.enabled = 1u;
        br_midi_apply_transport(command);
    }
    if (projected.period_q16) {
        if (br_clock_experiment.period_q16 != projected.period_q16 || !br_midi_clock_bpm)
            br_midi_clock_bpm = (uint32_t)fm1_clock_div64((uint64_t)FS * 60u << 16,
                                          projected.period_q16 * 24u, 0);
        br_clock_experiment.period_q16 = projected.period_q16;
        br_clock_experiment.phase_q16 = projected.phase_q16;
    }
    br_midi_clock_active = projected.locked;
}

/* Before lock, count delivered pulses. After two intervals permit the
 * same render lead as the locked planner but stall if a pulse is late.
 * A lone clock can sound the downbeat, never run a second step.
 * Keep this out of the inlined audio render loop on the FM-1. */
BR_POLY_COLD static void br_clock_span(uint32_t n)
{
    fm1_midi_clock_t *c = &br_clock_experiment.follower;
    uint64_t period = br_clock_experiment.period_q16;
    if (br_clock_experiment.pulse_tracks && !c->locked) {
        uint64_t delta = br_clock_experiment.render_frame + n - c->last_tick;
        uint64_t limit = (period >> 16) + (c->acquisition_raw_intervals >= 2u ?
                         br_clock_experiment.lead_frames + n : 0u);
        uint64_t sub = fm1_clock_div64((delta < limit ? delta : limit) << 32, period, 0);
        uint64_t end = c->acquisition_origin_q16 + ((uint64_t)c->acquisition_raw_intervals << 16)
                     + sub;
        br_clock_experiment.phase_q16 = br_clock_experiment.phase_end_q16;
        if (end > br_clock_experiment.phase_q16) br_clock_experiment.phase_end_q16 = end;
    } else {
        br_clock_experiment.phase_end_q16 = br_clock_experiment.phase_q16 +
            fm1_clock_div64((uint64_t)n << 32, period, 0);
    }
}

/* Advance the step and its gates, microtiming and retriggers together.
 * End this mode at the first real step boundary after lock per track. */
BR_COLD_SIZE static uint32_t br_clock_step_frames(uint32_t p, uint32_t n)
{
    uint64_t start = br_clock_experiment.phase_q16;
    uint64_t end = br_clock_experiment.phase_end_q16;
    uint64_t next = br_clock_experiment.track[p].target_phase_q16;
    uint32_t left = br_seq_frames[p];
    if (end < next)
        return (uint32_t)fm1_clock_div64((end - start) * left, next - start, 0);
    if (br_clock_experiment.follower.locked) br_clock_experiment.pulse_tracks &= ~(1u << p);
    uint32_t extra = (uint32_t)(((end - next) * br_clock_experiment.period_q16) >> 32);
    return left + (extra < n ? extra : n);
}
#endif

/* A played note's end that would land in the block that started its part's note (both late behind a
 * long stall, or a note shorter than a block) waits here one block, so the note sounds for at least a
 * block instead of not at all. Anything later for that part applies it first: per part, order holds. */
BR_POLY_COLD static void br_note_off_apply(uint32_t e)
{
    uint32_t p = (e >> 28) & 3u, note = (e >> 21) & 127u;
    if (p < BR_SYNTH_PARTS) br_live_note_off(p, note);
    else br_release_note(p, note);
}
/* The slot of part p's note. */
static inline uint32_t br_note_held_slot(uint32_t p, uint32_t note)
{
    return p < BR_SYNTH_PARTS ? p : BR_SYNTH_PARTS + br_drum_lane(note);
}
/* mask: a bit for each slot (BR_NOTE_HELD_KIT: the four lanes). */
#define BR_NOTE_HELD_KIT (((1u << BR_DRUM_LANES) - 1u) << BR_SYNTH_PARTS)
#define BR_NOTE_HELD_PARTS(parts) (((parts) & ((1u << BR_SYNTH_PARTS) - 1u)) | (((parts) >> BR_DRUM_PART) & 1u ? BR_NOTE_HELD_KIT : 0u))
BR_POLY_COLD static void br_note_held_off_apply(uint32_t mask)
{
    uint32_t q;
    for (q = 0u; q < BR_NOTE_HELD_SLOTS; ++q)
        if (((mask >> q) & 1u) && br_note_held_off[q]) {
            uint32_t e = br_note_held_off[q];
            br_note_held_off[q] = 0u;
            br_note_off_apply(e);
        }
}

BR_POLY_COLD static void br_take_events(void)
{
    /* Parts whose note starts in this block or later (staggered): a played end for them waits. */
    uint32_t started = br_note_starts_pending();
    /* This block's start tick (blocks are BR_BLOCK frames; on the unit one block is one half). */
    br_note_block_tick = br_note_half_tick + BR_NOTE_FRAMES_TICKS(br_note_frames);
    br_note_frames += BR_BLOCK;
    br_deferred_starts_run();
    br_note_held_off_apply(BR_NOTE_HELD_PARTS(15u & ~started));   /* ends held from the last block */
    started |= br_note_starts_pending();
    while (br_event_read != br_event_write) {
        uint32_t e = br_events[br_event_read & BR_EVENT_MASK];
        uint32_t op = e >> 30, p = (e >> 28) & 3u;
        uint32_t note = (e >> 21) & 127u, vel = (e >> 14) & 127u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        if (op == 0u && br_event_generation[br_event_read & BR_EVENT_MASK] !=
                        br_midi_clock_generation) {
            RING_PUBLISH(); br_event_read++;
            continue;
        }
        if (op == 0u && (e & 0x100u)) {
            uint32_t timestamp = br_event_timestamp[br_event_read & BR_EVENT_MASK];
            if (br_midi_clock_enabled && !br_clock_event(e & 255u, timestamp)) break;
            RING_PUBLISH(); br_event_read++;
            continue;
        }
#endif
        if ((op == BR_EVENT_ON || op == BR_EVENT_OFF) && br_note_waits(br_event_read & BR_EVENT_MASK)) break;
        if (op != 0u) {
            uint32_t timed = br_event_timestamp[br_event_read & BR_EVENT_MASK] && br_note_clock_valid;
            /* a note or its end: only that note's own waiting end (another kit lane keeps its own) */
            br_note_held_off_apply(op == BR_EVENT_STOP ? BR_NOTE_HELD_PARTS(p == 3u && note == 127u && vel == 127u ? 15u : 1u << p)
                                                       : 1u << br_note_held_slot(p, note));
            if (timed && op == BR_EVENT_OFF && !br_note_hurry &&
                ((started | br_note_starts_pending()) & (1u << p))) {
                br_note_held_off[br_note_held_slot(p, note)] = e;
                RING_PUBLISH(); br_event_read++;
                continue;
            }
            if (timed && op == BR_EVENT_ON) started |= 1u << p;
        }
        RING_PUBLISH();
        br_event_read++;
        if (op == BR_EVENT_OFF) { br_note_off_apply(e); continue; }
        if (op == 0u) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
            if ((e & 255u) == 0xFCu && br_midi_clock_enabled) {
                br_clock_experiment.follower.running = 0u;
                br_clock_experiment.follower.pending = 0u;
                br_clock_experiment.suspect_pause = 0u;
                br_clock_experiment.wait_transport = 0u;
                br_clock_experiment.follower.phase_q16 = br_clock_experiment.phase_end_q16;
                br_clock_experiment.follower.phase_remainder = 0u;
            }
#endif
            br_midi_apply_transport(e & 255u);
        }
        else if (op == BR_EVENT_ON) {
            /* Keep the muted tails silent. A key played while stopped
             * opens only its own track or drum lane until Continue. */
            if (br_midi_paused && br_song_live)
                br_song_latch(br_song_live & ~(1u << br_note_held_slot(p, note)));
            if (p < BR_SYNTH_PARTS) {
                br_live_channel = (uint8_t)br_mpe_tag_channel(e & 0x3fffu);
                br_live_note_on(p, note, vel);
                br_live_channel = 0u;
            }
            else br_start_note(p, note, vel, 0u);
        }
        else if (op == BR_EVENT_STOP) {
            if (p == 3u && note == 127u && vel == 127u) {
                uint32_t i; for (i = 0; i < BR_PARTS; ++i) br_stop_part(i);
            }
            else br_stop_part(p);
        }
    }
    if (br_event_read == br_event_write) br_note_hurry = 0u;
    if (br_midi_transport_overflow) {
        br_midi_transport_overflow = 0u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        if (br_midi_clock_enabled) br_clock_fail(BR_CLOCK_FAIL_OVERFLOW);
        else
#endif
            br_midi_apply_transport(0xFCu);
    }
    if (br_panic_parts) {
        uint32_t mask = br_panic_parts, p;
        br_panic_parts = 0;
        for (p = 0; p < BR_PARTS; ++p)
            if (mask & (1u << p)) {
                for (uint32_t q = 0u; q < BR_NOTE_HELD_SLOTS; ++q)
                    if (BR_NOTE_HELD_PARTS(1u << p) & (1u << q)) br_note_held_off[q] = 0u;
                br_stop_part(p);
            }
    }
}

BR_POLY_COLD static void br_select_mode(uint32_t p)
{
    if (!br_preset_allowed_on_part(p, br_cached_sound[p].preset)) {
        br_cached_sound[p].preset = br_default_part_preset(p);
        br_effective_valid[p] = 0u;
    }
    uint8_t mode = br_is_kit(br_cached_sound[p].preset) ? 4u : 3u;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (br_is_plaits(br_cached_sound[p].preset)) mode = 3u;
#endif
    uint8_t preset = (uint8_t)br_cached_sound[p].preset;
    if (preset == br_active_preset[p]) return;
    /* Plaits owns model activation inside Voice::Render. Preserve the track's
     * live gate/envelope, modulation phase, filter state and note lengths when
     * only its model changes. Initial construction still takes the path below. */
    if (mode == 3u && br_mode[p] == 3u && br_active_preset[p] != 255u) {
        br_active_preset[p] = preset;
        return;
    }
    br_mode[p] = mode;
    br_active_preset[p] = preset;
    br_env[p].stage = BR_ENV_OFF;
    br_env[p].amp = 0;
    br_filter_init(&br_filter[p]);
    br_mod_init(&br_mod_state[p], 0x4D4F4400u + p + preset);
    br_active_raw_note[p] = br_active_dsp_note[p] = 255u;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (mode == 4u) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        void *states[BR_DRUM_LANES];
        uint32_t lane;
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
            states[lane] = br_plaits_kit_lane_state(p, lane);
        plaits_kit_init_quad(states, 0x42520021u + p);
#else
        plaits_kit_init_pair(br_plaits_kit_pair_state(p, BR_KIT_LANES_A),
            br_plaits_kit_pair_state(p, BR_KIT_LANES_B), 0x42520021u + p);
#endif
    }
    else if (mode == 3u) {
#if BR_CHORD_VOICE
        if (p < BR_SYNTH_PARTS) ++br_dsp_generation[p];
#endif
        plaits_state_init(br_dsp[p].plaits, 0x42520021u + p);
        plaits_prepare_model(br_dsp[p].plaits,
                             (uint32_t)preset - BR_FIRST_PLAITS);
    }
#endif
    br_seq_note[p] = 255u;
    br_seq_tie[p] = 0;
    br_seq_gate_frames[p] = 0;
    for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
        br_seq_lane_gate_frames[p][lane] = 0u;
}

BR_COLD_SIZE static uint32_t br_step_base_duration(uint32_t p)
{
    uint32_t division = br_bound(BR_PLAY_FIELD(p, division), 2u);
    uint32_t quarter = br_tempo_quarter_frames();
    uint32_t base = quarter / (2u << division);
    return base ? base : 1u;
}

BR_COLD_SIZE static uint32_t br_step_duration_from_base(uint32_t p, uint32_t step, uint32_t base)
{
    /* Track 1's legacy swing field is the shared project setting. Older
     * projects with different track values retain their bytes on save. */
    uint32_t swing;
    (void)p;
    swing = br_bound(br_swing, BR_SWING_MAX);
    if (step & 1u) base = base * (128u - swing) / 128u;
    else base = base * (128u + swing) / 128u;
    return base ? base : 1u;
}

/* The step's frames with the fraction carried to the next step, so that every track keeps to the quarter note
 * whatever its SPEED: 1/8, 1/16 and 1/32 steps, swung or not, meet again on each beat. A step cut to whole frames
 * on its own made the faster tracks run ahead. */
BR_COLD_SIZE static uint32_t br_seq_step_carried(uint32_t p, uint32_t step)
{
    uint32_t swing = br_bound(br_swing, BR_SWING_MAX);
    uint32_t left = ((br_tempo_quarter_frames() * (step & 1u ? 128u - swing : 128u + swing)) <<
                     (2u - br_bound(BR_PLAY_FIELD(p, division), 2u))) + br_seq_carry[p];
    br_seq_carry[p] = left & 1023u;
    return left >> 10u ? left >> 10u : 1u;
}

static uint32_t br_step_duration(uint32_t p, uint32_t step)
{
    return br_step_duration_from_base(p, step, br_step_base_duration(p));
}

BR_COLD_SIZE BR_AUDIO_API uint32_t br_engine_step_duration(uint32_t p, uint32_t step)
{
    (void)step;
    return p < BR_PARTS ? br_step_base_duration(p) : 1u;
}

BR_COLD_SIZE static uint32_t br_seq_random(uint32_t row)
{
    uint32_t x = br_seq_rng[row];
    if (!x) x = 0x9E3779B9u ^ (row + 1u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    br_seq_rng[row] = x ? x : 0x6D2B79F5u;
    return br_seq_rng[row];
}

BR_COLD_SIZE static uint32_t br_seq_is_pre_condition(uint32_t condition)
{
    return condition == BR_STEP_COND_PRE || condition == BR_STEP_COND_NOT_PRE;
}

BR_POLY_COLD static uint32_t br_seq_condition_for_cycle(uint32_t row, uint32_t condition,
                                           uint32_t previous_valid,
                                           uint32_t previous_result, uint32_t cycle)
{
    if (condition == BR_STEP_COND_ALWAYS || condition >= BR_STEP_COND_COUNT)
        return 1u;
    if (condition <= 100u)
        return condition == 100u || (br_seq_random(row) % 100u) < condition;
    if (condition == BR_STEP_COND_FIRST) return cycle == 0u;
    if (condition == BR_STEP_COND_NOT_FIRST) return cycle != 0u;
    if (condition == BR_STEP_COND_PRE) return previous_valid && previous_result;
    if (condition == BR_STEP_COND_NOT_PRE) return !previous_valid || !previous_result;
    if (condition == BR_STEP_COND_NEI)
        return row != 0u && br_seq_prev_condition_valid[row - 1u] &&
               br_seq_prev_condition_result[row - 1u];
    if (condition == BR_STEP_COND_NOT_NEI)
        return row == 0u || !br_seq_prev_condition_valid[row - 1u] ||
               !br_seq_prev_condition_result[row - 1u];
    /* The fill state: the held panel control, or a song block in its fill bars. */
    if (condition == BR_STEP_COND_FILL) return (br_fill_active | (br_song_live & 0x80u)) != 0u;
    if (condition == BR_STEP_COND_NOT_FILL) return (br_fill_active | (br_song_live & 0x80u)) == 0u;
    if (condition >= BR_STEP_COND_AB_BASE) {
        uint32_t code = condition - BR_STEP_COND_AB_BASE;
        uint32_t denominator;
        for (denominator = 1u; denominator <= 8u; ++denominator) {
            uint32_t choices = denominator;
            if (code < choices) {
                uint32_t numerator = code + 1u;
                return cycle % denominator == numerator - 1u;
            }
            code -= choices;
        }
    }
    return 1u;
}

static uint32_t br_seq_condition_result(uint32_t row, uint32_t condition,
                                        uint32_t previous_valid, uint32_t previous_result)
{ return br_seq_condition_for_cycle(row, condition, previous_valid, previous_result, br_seq_cycle[row]); }

BR_COLD_SIZE static uint32_t br_seq_length_frames(uint32_t duration, uint32_t units)
{
    uint32_t frames;
    if (!units) units = BR_STEP_LENGTH_DEFAULT;
    if (units > BR_STEP_LENGTH_MAX) units = BR_STEP_LENGTH_MAX;
    frames = (duration * units + 15u) / 16u;
    return frames ? frames : 1u;
}

/* How long a step's note is held. Internal clock: from the quarter note, rounded up, so a note of whole steps lasts
 * until the step it ends on begins (steps carry their fractions, br_seq_step_carried) and a tie is not cut before it. */
BR_COLD_SIZE static uint32_t br_seq_gate_length(uint32_t p, uint32_t frozen_base_duration, uint32_t units)
{
    uint32_t steps = 32u << br_bound(BR_PLAY_FIELD(p, division), 2u);
    if (frozen_base_duration) return br_seq_length_frames(frozen_base_duration, units);
    if (!units) units = BR_STEP_LENGTH_DEFAULT;
    if (units > BR_STEP_LENGTH_MAX) units = BR_STEP_LENGTH_MAX;
    return (br_tempo_quarter_frames() * units + steps - 1u) / steps;
}

BR_COLD_SIZE static void br_seq_note_expire(uint32_t p)
{
    if (br_seq_note[p] != 255u) br_release_note(p, br_seq_note[p]);
    br_midi_out_note_off(BR_MIDI_OUT_SEQ, p);
    br_seq_note[p] = 255u;
    br_seq_tie[p] = 0u;
    br_seq_gate_frames[p] = 0u;
    br_seq_deferred_off[p] = 0u;
}

BR_POLY_COLD static void br_start_sequence_kit_voice(uint32_t p, uint32_t lane,
                                       uint32_t voice_id, uint32_t velocity,
                                       uint32_t pitch)
{
    br_sound_t *sound = &br_effective_sound[p];
#if BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE
    br_pair_first = BR_PAIR_BLOCKED;   /* sequenced lanes do not go through br_start_note */
#endif
    uint32_t note = br_drum_lane_note(lane);
    int32_t pitch_delta = (int32_t)pitch - (int32_t)BR_STEP_PITCH_DEFAULT;
    int32_t pitched_note = (int32_t)note + pitch_delta;
    if (pitched_note < 0) pitched_note = 0;
    if (pitched_note > 127) pitched_note = 127;
    if (!br_kit_lane_silent(p, lane)) {
        br_mod_note_on(&br_mod_state[p], &br_cached_mod[p],
                       (uint32_t)pitched_note, velocity);
        br_kit_env_hit(p, (uint32_t)pitched_note, velocity, sound);
    }
    /* Sent for a silent lane too: a lane turned down can still play the other gear. */
    if (p == BR_DRUM_PART) br_midi_out_kit_hit(lane, velocity);
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (sound->preset == BR_KIT_PLAITS) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        plaits_kit_note_on_voice_pitch_mask(
            br_plaits_kit_lane_state(p, lane), note, velocity,
            1u << lane, voice_id, pitch_delta);
#else
        uint32_t mask = lane < 2u ? BR_KIT_LANES_A : BR_KIT_LANES_B;
        plaits_kit_note_on_voice_pitch_mask(
            br_plaits_kit_pair_state(p, mask), note, velocity, 1u << lane,
            voice_id, pitch_delta);
#endif
        return;
    }
#else
    (void)voice_id; (void)pitch_delta; (void)velocity; (void)note;
#endif
}

/* Emit one step/voice with the original conditional and gate behavior. */
#if defined(BR_PATTERN_TRANSITION_TEST)
static uint32_t br_pattern_test_hits[BR_PARTS][BR_DRUM_LANES];
#endif
BR_POLY_COLD static void br_seq_fire_timed(uint32_t p, uint32_t pos, uint32_t event_lane, uint32_t cycle,
                              uint32_t frozen_base_duration)
{
    uint32_t word = BR_PLAY_STEP(p, pos);
    uint32_t base_duration = frozen_base_duration ? frozen_base_duration : br_step_base_duration(p);
    if (br_is_kit(br_cached_sound[p].preset)) {
        uint32_t hits = BR_STEP_HIT(word), lane;
        for (lane = event_lane; lane == event_lane && lane < BR_DRUM_LANES; ++lane) {
            uint32_t condition, active, units, voice, velocity, pitch;
            uint32_t row = BR_SYNTH_PARTS + lane;
            if (!(hits & (1u << lane))) continue;
            condition = br_play_condition(p, pos, lane);
            if (condition != BR_STEP_COND_ALWAYS) {
                active = br_seq_condition_for_cycle(row, condition,
                    br_seq_prev_condition_valid[row],
                    br_seq_prev_condition_result[row], cycle);
                if (!br_seq_is_pre_condition(condition)) {
                    br_seq_prev_condition_valid[row] = 1u;
                    br_seq_prev_condition_result[row] = (uint8_t)active;
                }
                if (!active) continue;
            }
            velocity = BR_PLAY_META(kit_velocity, pos, lane);
            if (!velocity) continue;
            units = BR_PLAY_META(kit_length, pos, lane);
            br_seq_lane_gate_frames[p][lane] = units ?
                br_seq_gate_length(p, frozen_base_duration, units) : 0u;
            voice = 255u;   /* the lane's sound, unless the step has its own */
            pitch = br_play_pitch(p, pos, lane);
            {
                br_retrig_t *r = &br_retrig[lane];
                uint32_t setting = BR_PLAY_META(kit_retrig, pos, lane);
                if (setting & BR_STEP_SOUND_MASK) {   /* the step's own sound; its repeats play it too */
                    uint32_t choices = br_effective_sound[p].drum_voice_mask;
                    voice = br_drum_lane_voice(lane, br_drum_step_choice(br_drum_lane_choice(choices, lane), setting));
                }
                /* An actual hit replaces any earlier repeat, even in this block. */
                memset(r, 0, sizeof *r);
                r->count = setting & 7u;
                if (r->count) {
                    uint32_t quarter = frozen_base_duration ?
                        base_duration * (2u << br_bound(BR_PLAY_FIELD(p, division), 2u)) : br_tempo_quarter_frames();
                    r->interval = (quarter << ((setting >> 3) & 7u)) / 32u;
                    if (!r->interval) r->interval = 1u;
                    r->remaining = r->interval;
                    r->gate = br_seq_lane_gate_frames[p][lane];
                    r->step = (uint8_t)pos; r->setting = (uint8_t)setting;
                    r->voice = (uint8_t)voice; r->velocity = (uint8_t)velocity;
                    r->pitch = (uint8_t)pitch;
                }
            }
            br_start_sequence_kit_voice(p, lane, voice, velocity, pitch);
#if defined(BR_PATTERN_TRANSITION_TEST)
            ++br_pattern_test_hits[p][lane];
#endif
        }
        br_seq_gate_frames[p] = 0u;
    } else {
        uint32_t active = !!(word & BR_STEP_ON), note = BR_STEP_NOTE(word);
        uint32_t condition = br_play_condition(p, pos, 0u);
        uint32_t velocity = BR_STEP_VEL(word), tie = !!(word & BR_STEP_TIE);
        if (active) {
            uint32_t metadata_velocity = BR_PLAY_META(synth_velocity, p, pos);
            if (metadata_velocity < 128u) {
                velocity = metadata_velocity;
                if (!velocity) active = 0u;
            } else if (!velocity) velocity = 100u;
        }
        if (active && condition != BR_STEP_COND_ALWAYS) {
            active = br_seq_condition_for_cycle(p, condition,
                br_seq_prev_condition_valid[p],
                br_seq_prev_condition_result[p], cycle);
            if (!br_seq_is_pre_condition(condition)) {
                br_seq_prev_condition_valid[p] = 1u;
                br_seq_prev_condition_result[p] = (uint8_t)active;
            }
        }
        if (active) {
            uint32_t prev_tied = br_seq_note[p] != 255u && br_seq_tie[p];
            uint32_t slide = 0u; /* Plaits retriggers retain envelope continuity. */
            uint32_t sustain =
                prev_tied && br_seq_note[p] == note;
            if (br_seq_note[p] != 255u && !sustain && !slide)
                br_release_note(p, br_seq_note[p]);
            if (!sustain) br_start_note(p, note, velocity, slide);
            br_seq_sounded |= (uint8_t)(1u << p);
#if BR_CHORD_VOICE
            if (!sustain) br_chord_voice_step(p, word, velocity);
#endif
            if (!sustain) br_midi_out_step_on(p, word, velocity);
#if defined(BR_PATTERN_TRANSITION_TEST)
            if (!sustain) ++br_pattern_test_hits[p][0];
#endif
            br_seq_note[p] = (uint8_t)note;
            br_seq_tie[p] = (uint8_t)tie;
            br_seq_deferred_off[p] = 0u;
            br_seq_gate_frames[p] = br_seq_gate_length(
                p, frozen_base_duration, br_play_length(p, pos, 0u));
        } else {
            /* An empty or failed conditional step does not truncate the
             * current note; it only breaks a tie chain. Its own deadline
             * remains responsible for the matching note-off. */
            br_seq_tie[p] = 0u;
        }
    }
}

static void br_seq_fire(uint32_t p, uint32_t pos, uint32_t lane, uint32_t cycle)
{ br_seq_fire_timed(p, pos, lane, cycle, 0u); }

BR_COLD_SIZE static void br_micro_schedule_timed(uint32_t part, uint32_t step, uint32_t lane,
                                    uint32_t delay, uint32_t cycle, uint32_t clock_base)
{
    /* First free slot, as before. Slot order breaks ties between events. */
    uint32_t free_slots = ~br_micro_active[part] & ((1u << BR_SEQ_EVENT_SLOTS) - 1u);
    if (!free_slots) return;
    uint32_t i = __builtin_ctz(free_slots);
    br_micro_event_t *event = &br_micro_event[part][i];
    event->remaining = delay; event->cycle = cycle; event->step = (uint8_t)step;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    event->clock_base_duration = clock_base;
#else
    (void)clock_base;
#endif
    event->lane = (uint8_t)lane;
    br_micro_active[part] |= 1u << i;
}
static void br_micro_schedule(uint32_t part, uint32_t step, uint32_t lane, uint32_t delay, uint32_t cycle)
{ br_micro_schedule_timed(part, step, lane, delay, cycle, 0u); }
/* Fire simultaneous events in ascending slot order. Return the first
 * positive deadline while the outstanding events are in hand. */
BR_COLD_SIZE static uint32_t br_micro_due(uint32_t part)
{
    uint32_t next = UINT32_MAX;
    for (uint32_t bits = br_micro_active[part]; bits; bits &= bits - 1u) {
        uint32_t i = __builtin_ctz(bits);
        br_micro_event_t *event = &br_micro_event[part][i];
        if (!event->remaining) {
            uint32_t step = event->step, lane = event->lane, cycle = event->cycle;
            br_micro_active[part] &= ~(1u << i);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
            br_seq_fire_timed(part, step, lane, cycle, event->clock_base_duration);
#else
            br_seq_fire(part, step, lane, cycle);
#endif
        } else if (event->remaining < next) next = event->remaining;
    }
    return next;
}
/* Punch-in loop: while the effect is held the sequencer repeats a slice of the
 * bar, starting at the step that was playing. A shadow position keeps counting
 * as if playback had continued, so releasing resumes in sync. */
static uint8_t br_loop_on[BR_PARTS], br_loop_start[BR_PARTS], br_loop_i[BR_PARTS],
               br_loop_shadow[BR_PARTS];

#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
/* Bind and retire require a stopped/quiescent renderer except submission
 * to the publication mailbox. A retired slot must be released by the host
 * after every prior audio worker has joined. */
BR_COLD_SIZE BR_AUDIO_API int br_pattern_irq_audio_bind(br_pattern_irq_publication *pub)
{
    if (!pub || (br_pattern_host_publication && br_pattern_host_publication != pub) ||
        br_playing || br_midi_paused || br_pattern_irq_gate ||
        br_pattern_irq_foreground_busy || br_pattern_host_retired != BR_PATTERN_IRQ_NO_SLOT ||
        pub->outstanding || pub->writer_slot != BR_PATTERN_IRQ_NO_SLOT ||
        pub->request_seq != pub->audio_seen || pub->ack_seq != pub->audio_seen ||
        pub->audio_retired != BR_PATTERN_IRQ_NO_SLOT) return 0;
    br_pattern_host_publication = pub;
    br_pattern_host_snapshot = 0;
    br_pattern_irq_gate = br_pattern_irq_return_request = 0u;
    br_pattern_irq_foreground_busy = br_pattern_irq_late_blocks = 0u;
    br_pattern_host_due = br_pattern_host_bars = br_pattern_host_error = 0u;
    return 1;
}
/* Claim/release are foreground-only, with audio IRQ masked for the check
 * and claim. Do not wrap the actual input processing in a long IRQ mask. */
/* Stopped recovery only: caller must exclude the audio IRQ, quiesce source
 * workers and all editors, and resolve/cancel the bank transaction first.
 * A paused MIDI position is not reset here: the caller must establish a
 * fully stopped transport and use a fresh Start for a new bar origin. */
BR_POLY_COLD BR_AUDIO_API int br_pattern_irq_audio_reset(br_pattern_irq_publication *pub)
{
    if (!pub || pub != br_pattern_host_publication || br_playing || br_midi_paused || br_pattern_irq_gate ||
        br_pattern_irq_return_request || br_pattern_irq_foreground_busy ||
        br_pattern_host_retired != BR_PATTERN_IRQ_NO_SLOT ||
        pub->writer_slot != BR_PATTERN_IRQ_NO_SLOT ||
        pub->request_seq != pub->audio_seen || pub->ack_seq != pub->audio_seen ||
        pub->audio_retired != BR_PATTERN_IRQ_NO_SLOT) return 0;
    br_pattern_irq_poll(pub);
    if (pub->outstanding) return 0;
    br_pattern_host_publication = pub;
    br_pattern_host_snapshot = 0;
    br_pattern_host_error = 0u;
    br_pattern_host_reset_clock();
    return 1;
}
BR_AUDIO_API uint32_t br_pattern_irq_edits_blocked(void)
{ return br_pattern_irq_gate; }
BR_AUDIO_API uint32_t br_pattern_irq_bar_count(void)
{ return br_pattern_host_bars; }
BR_AUDIO_API uint32_t br_pattern_irq_late_count(void)
{ return br_pattern_irq_late_blocks; }
BR_AUDIO_API uint32_t br_pattern_irq_error(void)
{ return br_pattern_host_error; }
BR_AUDIO_API int br_pattern_irq_foreground_claim(void)
{
    if (br_pattern_irq_gate || br_pattern_irq_foreground_busy) return 0;
    /* Once a queued swap has missed its bar line, let audio take the
     * next block before input can claim the pattern again. Stop and
     * fault recovery must still be able to cancel a pending switch. */
    if (br_pattern_host_wait && br_playing && !br_pattern_host_error) return 0;
    br_pattern_irq_foreground_busy = 1u; fm1_memory_publish_sync(); return 1;
}
BR_AUDIO_API void br_pattern_irq_foreground_release(void)
{ fm1_memory_publish_sync(); br_pattern_irq_foreground_busy = 0u; }
/* Called after writing every target field to globals, with competing writers
 * gated. Audio switches back to globals and acknowledges in a later block. */
BR_AUDIO_API int br_pattern_irq_globals_ready(void)
{
    if (!br_pattern_irq_gate || br_pattern_irq_return_request) return 0;
    fm1_memory_publish_sync(); br_pattern_irq_return_request = 1u; return 1;
}
BR_COLD_SIZE static void br_pattern_host_reset_clock(void)
{
    br_pattern_host_due = 0u; br_song_ahead = 0u; br_pattern_host_wait = 0u;
    br_pattern_irq_internal_quarter = br_tempo_quarter_frames();
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled &&
        !fm1_pattern_bar_external_start(&br_pattern_host_clock, br_clock_experiment.phase_q16))
        br_pattern_host_error = 1u;
#endif
}
BR_COLD_SIZE static void br_pattern_host_clock_shift(uint64_t shift)
{
    if (br_pattern_host_publication && !fm1_pattern_bar_external_shift(&br_pattern_host_clock, shift))
        br_pattern_host_error = 1u;
}
BR_POLY_COLD static void br_pattern_host_begin_block(void)
{
    uint32_t p;
    unsigned old;
    const br_pattern_snapshot *next;
    if (br_song_take && (!br_song_ahead || !br_playing)) br_song_latch(br_song_next);
    if (!br_pattern_host_publication) return;
    if (br_pattern_irq_return_request) {
        fm1_memory_publish_sync();
        br_pattern_host_snapshot = 0;
        if (!br_pattern_irq_retire(br_pattern_host_publication, br_pattern_host_retired)) {
            br_pattern_host_error = 1u; return;
        }
        br_pattern_host_retired = BR_PATTERN_IRQ_NO_SLOT;
        br_pattern_irq_return_request = 0u;
        fm1_memory_publish_sync(); br_pattern_irq_gate = 0u;
    }
    if (br_pattern_host_error || !br_playing || !br_pattern_host_due) return;
    if (br_pattern_irq_foreground_busy) {
        /* The main loop holds the claim for its whole pass, drawing included, so this is the usual
         * case on the instrument. The bar count and the pattern swap wait for it; the song's block
         * state and the song's end do not (they touch no snapshot): taken now, on the bar line.
         * br_song_ahead tells the foreground the state is one bar ahead of its playhead. */
        ++br_pattern_irq_late_blocks; br_pattern_host_until = 0u;
        if (!br_song_ahead) {
            br_song_ahead = 1u; br_song_latch(br_song_next);
            if (br_song_live & 0x80000000u) br_playing = 0u;
        }
        return;
    }
    if (br_pattern_host_retired != BR_PATTERN_IRQ_NO_SLOT) { br_pattern_host_error = 1u; return; }
    br_pattern_host_due = 0u; ++br_pattern_host_bars;
    if (br_song_ahead) br_song_ahead = 0u; else br_song_latch(br_song_next);
    if (br_song_live & 0x80000000u) { br_playing = 0u; return; }
    next = br_pattern_irq_boundary(br_pattern_host_publication, &old);
    if (!next) { br_pattern_host_error = 1u; return; }
    if (old == BR_PATTERN_IRQ_NO_SLOT) return;
    br_pattern_irq_gate = 1u; fm1_memory_publish_sync();
    br_pattern_host_snapshot = next; br_pattern_host_retired = old;
    /* Restart all four track grids together. Old pending micro/retrigger
     * references must never be reinterpreted through the new snapshot.
     * Sounding voices and their gate deadlines remain in force; a matching
     * tied first note uses the ordinary sustain path. First-step negative
     * microtiming is clamped by the existing !br_seq_started rule. */
    memset(br_retrig, 0, sizeof br_retrig);
    for (p = 0; p < BR_PARTS; ++p) {
        br_micro_active[p] = 0u;
        br_seq_next[p] = br_seq_started[p] = 0u;
        br_seq_frames[p] = br_pattern_host_until;   /* the first step of the new pattern lands on the bar line */
        br_seq_carry[p] = 0u;
        br_loop_on[p] = 0u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        if (br_clock_experiment.enabled)
            fm1_mcs_start(&br_clock_experiment.track[p], br_clock_experiment.phase_q16);
#endif
    }
    memset(br_seq_cycle, 0, sizeof br_seq_cycle);
    memset(br_seq_skip, 0, sizeof br_seq_skip);
    memset(br_seq_prev_condition_valid, 0, sizeof br_seq_prev_condition_valid);
    memset(br_seq_prev_condition_result, 0, sizeof br_seq_prev_condition_result);
}
/* Keep position continuous in musical beats when local tempo changes. The
 * legacy elapsed counter is in frames, so scale its fraction before using the
 * new quarter duration rather than skipping beats on a large tempo jump. */
static void br_pattern_irq_normalize_internal(void)
{
    uint32_t quarter;
    if (!br_pattern_host_publication || !br_playing) return;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_midi_clock_enabled || br_clock_experiment.enabled) return;
#endif
    quarter = br_tempo_quarter_frames();
    if (br_pattern_irq_internal_quarter && quarter != br_pattern_irq_internal_quarter) {
        uint64_t phase = (uint64_t)br_metro_frames * quarter;
        br_metro_frames = (uint32_t)(phase / br_pattern_irq_internal_quarter);
        if (br_metro_frames >= quarter) br_metro_frames = quarter - 1u;
    }
    br_pattern_irq_internal_quarter = quarter;
}
BR_POLY_COLD static void br_pattern_irq_check_external_gap(void)
{
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    int result;
    if (!br_pattern_host_publication || !br_playing || br_pattern_host_error ||
        !br_clock_experiment.enabled || !br_clock_experiment.period_q16) return;
    /* After a half that was never rendered (gap_block) the gap before this block may be one half longer. */
    result = fm1_pattern_bar_external_gap(&br_pattern_host_clock,
        br_clock_experiment.phase_q16, br_clock_experiment.phase_end_q16 + (br_clock_experiment.gap_block ?
            br_clock_experiment.phase_end_q16 - br_clock_experiment.phase_q16 : 0u));
    if (result < 0 || (result && br_pattern_host_due)) br_pattern_host_error = 1u;
    else if (result) br_pattern_host_due = 1u;
#endif
}
static void br_pattern_host_end_block(uint32_t n)
{
    int result;
    if (!br_pattern_host_publication || !br_playing || br_pattern_host_error) return;
    if (!br_pattern_host_due) br_pattern_host_until = 0u;   /* external clock: the swap stays at the block's start */
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled && br_clock_experiment.period_q16)
        result = fm1_pattern_bar_external(&br_pattern_host_clock,
            br_clock_experiment.phase_q16, br_clock_experiment.phase_end_q16);
    else if (br_midi_clock_enabled) return;
    else
#endif
    {
        result = fm1_pattern_bar_internal(br_global_beat, br_metro_frames,
                                         br_pattern_irq_internal_quarter, n);
        /* Frames from the start of this block to the bar line. */
        if (result > 0)
            br_pattern_host_until = (4u - br_global_beat) * br_pattern_irq_internal_quarter - br_metro_frames;
    }
    if (result < 0) br_pattern_host_error = 1u;
    else if (result && br_pattern_host_due) br_pattern_host_error = 1u;
    else if (result) br_pattern_host_due = 1u;
}
#endif

BR_COLD_SIZE static void br_seq_count_cycle(uint32_t p)
{
    if (p == BR_DRUM_PART) {
        for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
            ++br_seq_cycle[BR_SYNTH_PARTS + lane];
    } else ++br_seq_cycle[p];
}

/* Parameter locks (instrument.h). Small code: none of this is in a render loop. */
#if defined(__clang__)
#define BR_PLOCK_CODE __attribute__((minsize, noinline))
#else
#define BR_PLOCK_CODE
#endif
BR_PLOCK_CODE volatile uint32_t *br_plock_field(volatile br_sound_t *s, uint32_t part, uint32_t slot)
{
    static const uint8_t word[BR_PLOCK_SLOTS] = {
        offsetof(br_sound_t, timbre) / 4u, offsetof(br_sound_t, plaits_harmonics) / 4u,
        offsetof(br_sound_t, color) / 4u, offsetof(br_sound_t, plaits_aux) / 4u,
        offsetof(br_sound_t, filter) / 4u, offsetof(br_sound_t, filter_resonance) / 4u,
        offsetof(br_sound_t, filter_env_depth) / 4u, offsetof(br_sound_t, filter_keytrack) / 4u
    };
    return part == BR_DRUM_PART && slot == 3u ? &s->gate : &s->preset + word[slot];   /* (preset is the first word) */
}
/* With a sound: also counts for the foreground's redraw and has the next block take the sound afresh. */
volatile uint32_t br_plock_fired;
BR_PLOCK_CODE uint32_t br_plock_apply(const uint32_t *t, uint32_t key, volatile br_sound_t *s)
{
    uint32_t i, mask = 0u;
    if (t[BR_PLOCK_MAX] != BR_PLOCK_MAGIC) return 0u;
    for (i = 0u; i < BR_PLOCK_MAX; ++i) if ((t[i] & 0xf8ffu) == key) {
        uint32_t slot = (t[i] >> 8u) & 7u;
        mask |= 1u << slot;
        if (s) *br_plock_field(s, key >> 6u, slot) = (uint32_t)(int32_t)(int16_t)(t[i] >> 16u);
    }
    if (s && mask) { br_cached_revision[key >> 6u] = 0xFFFFFFFFu; br_plock_fired++; }
    return mask;
}
BR_PLOCK_CODE void br_plock_clear(uint32_t *t, uint32_t key, uint32_t mask)
{
    uint32_t i;
    if (t[BR_PLOCK_MAX] != BR_PLOCK_MAGIC) return;
    for (i = 0u; i < BR_PLOCK_MAX; ++i) if ((t[i] & mask) == key) t[i] = 0xffffffffu;
}
BR_PLOCK_CODE uint32_t br_plock_put(uint32_t *t, uint32_t key, uint32_t slot, uint32_t value)
{
    uint32_t i;
    if (t[BR_PLOCK_MAX] != BR_PLOCK_MAGIC) { memset(t, 255, BR_PLOCK_MAX * 4u); t[BR_PLOCK_MAX] = BR_PLOCK_MAGIC; }
    key |= slot << 8u;
    br_plock_clear(t, key, 0xffffu);               /* its earlier value, then the first free entry */
    for (i = 0u; i < BR_PLOCK_MAX; ++i) if (t[i] == 0xffffffffu) { t[i] = key | value << 16u; return 1u; }
    return 0u;
}
BR_POLY_COLD static void br_seq_step(uint32_t p)
{
    uint32_t length = br_bound(BR_PLAY_FIELD(p, length), BR_STEPS), pos = br_seq_next[p];
    uint32_t duration, base_duration, next, unit, lanes, loop_next = 0xffffffffu;
    if (!length) length = 1u;
    if (pos >= length) {
        /* The pattern was shortened past the playhead: this wrap starts a new
         * cycle, as the ordinary wrap at the end of the last step does. */
        pos = 0u;
        br_seq_count_cycle(p);
    }
    base_duration = br_step_base_duration(p);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled) {
        uint64_t base_q16 = br_clock_experiment.period_q16 * 24u >>
            (1u + br_bound(BR_PLAY_FIELD(p, division), 2u));
        base_duration = (uint32_t)(base_q16 >> 16);
        if (!base_duration) base_duration = 1u;
    }
#endif
    if (br_punch_effect == 1u && br_playing) {
        uint32_t span = ((4u * br_tempo_quarter_frames()) >> (br_punch_loop_len & 3u)) / base_duration;
        if (span < 1u) span = 1u;
        if (span > length) span = length;
        if (!br_loop_on[p]) {          /* the step in flight is the loop's first */
            br_loop_on[p] = 1u;
            br_loop_start[p] = (uint8_t)(br_step_pos[p] % length);
            br_loop_i[p] = (uint8_t)(1u % span);
            br_loop_shadow[p] = (uint8_t)pos;
        }
        if (br_loop_i[p] >= span) br_loop_i[p] %= span;
        pos = (br_loop_start[p] + br_loop_i[p]) % length;
        br_loop_i[p] = (uint8_t)((br_loop_i[p] + 1u) % span);
        loop_next = (br_loop_start[p] + br_loop_i[p]) % length;
        br_loop_shadow[p] = (uint8_t)((br_loop_shadow[p] + 1u) % length);
    } else if (br_loop_on[p]) {
        br_loop_on[p] = 0u;
        pos = br_loop_shadow[p] % length;
    }
    duration = br_seq_step_carried(p, pos);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled) duration = br_step_duration_from_base(p, pos, base_duration);
    if (br_clock_experiment.enabled && br_clock_experiment.period_q16) {
        uint64_t phase = br_clock_experiment.phase_q16 +
            fm1_clock_div64((uint64_t)br_clock_experiment.block_offset << 32, br_clock_experiment.period_q16, 0);
        uint32_t planned = fm1_mcs_next(&br_clock_experiment.track[p], phase,
            br_clock_experiment.period_q16, br_bound(BR_PLAY_FIELD(p, division), 2u),
            br_bound(br_swing, BR_SWING_MAX), pos);
        if (!planned) { br_clock_experiment.invalid = 1u; br_playing = 0u; }
        else duration = planned;
    }
#endif
    unit = base_duration / (16u >> br_bound(BR_PLAY_FIELD(p, division), 2u));
    if (!unit) unit = 1u;
    next = loop_next != 0xffffffffu ? loop_next : pos + 1u < length ? pos + 1u : 0u;
    lanes = br_is_kit(br_cached_sound[p].preset) ? BR_DRUM_LANES : 1u;
    br_step_pos[p] = pos;
    br_plock_apply(BR_PLAY_LOCKS, BR_PLOCK_KEY(p, pos), &br_part[p].sound);   /* the step's parameter locks */
    br_seq_current_duration[p] = duration; br_seq_micro_unit[p] = unit;
    /* One pair of step words for the whole kit. Only an enabled trigger
     * needs its microtiming metadata. */
    uint32_t word = BR_PLAY_STEP(p, pos), next_word = BR_PLAY_STEP(p, next);
    for (uint32_t lane = 0u; lane < lanes; ++lane) {
        uint32_t active = lanes == 1u ? (word & BR_STEP_ON) : ((BR_STEP_HIT(word) >> lane) & 1u);
        uint32_t next_active = lanes == 1u ? (next_word & BR_STEP_ON) : ((BR_STEP_HIT(next_word) >> lane) & 1u);
        uint32_t row = lanes == 1u ? p : BR_SYNTH_PARTS + lane;
        uint32_t cycle = br_seq_cycle[row];
        uint32_t skip = br_seq_skip[row] == pos + 1u;
        if (skip) br_seq_skip[row] = 0u;
        int32_t micro = active && !skip ? br_play_micro(p, pos, lane) : 0;
        if (active && !skip && (micro >= 0 || !br_seq_started[p])) {
            uint32_t delay = micro > 0 ? (uint32_t)micro * unit : 0u;
            if (delay >= duration) delay = duration - 1u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
            br_micro_schedule_timed(p, pos, lane, delay, cycle,
                br_clock_experiment.enabled ? base_duration : 0u);
#else
            br_micro_schedule(p, pos, lane, delay, cycle);
#endif
        }
        if (!next_active || br_seq_skip[row] == next + 1u) continue;
        int32_t next_micro = br_play_micro(p, next, lane);
        if (next_micro < 0) {
            uint32_t early = (uint32_t)(-next_micro) * unit;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
            br_micro_schedule_timed(p, next, lane, early < duration ? duration - early : 0u,
                cycle + (next == 0u), br_clock_experiment.enabled ? base_duration : 0u);
#else
            br_micro_schedule(p, next, lane, early < duration ? duration - early : 0u,
                              cycle + (next == 0u));
#endif
        }
    }
    if (lanes == 1u && !(word & BR_STEP_ON)) br_seq_tie[p] = 0u;
    br_seq_started[p] = 1u;
    br_seq_next[p] = (uint8_t)next;
    if (!next) br_seq_count_cycle(p);
    br_seq_frames[p] = duration;
}

BR_AUDIO_API uint32_t br_engine_record_clock(uint32_t p)
{
    return p < BR_PARTS ? br_seq_clock[p] : 0u;
}

BR_POLY_COLD BR_AUDIO_API void br_engine_record_position(uint32_t part, uint32_t *step,
                                                   uint32_t *elapsed, uint32_t *duration,
                                                   uint32_t *unit)
{
    uint32_t before, after, tries = 0u;
    br_record_position_t *pos;
    if (part >= BR_PARTS) { *step = *elapsed = 0u; *duration = *unit = 1u; return; }
    if (br_playing && !br_transport_prev) {
        uint32_t base = br_step_base_duration(part);
        uint32_t division = br_bound(BR_PLAY_FIELD(part, division), 2u);
        *step = *elapsed = 0u;
        *duration = br_step_duration_from_base(part, 0u, base);
        *unit = base / (16u >> division);
        if (!*unit) *unit = 1u;
        return;
    }
    pos = &br_record_position[part];
    do {
        before = pos->revision; RING_PUBLISH();
        *step = pos->step; *elapsed = pos->elapsed; *duration = pos->duration; *unit = pos->unit;
        RING_PUBLISH(); after = pos->revision;
    } while ((before != after || (before & 1u)) && ++tries < 4u);
    if (!*duration) {
        uint32_t base = br_step_base_duration(part);
        uint32_t division = br_bound(BR_PLAY_FIELD(part, division), 2u);
        *step = br_step_pos[part]; *elapsed = 0u;
        *duration = br_step_duration_from_base(part, *step, base);
        *unit = base / (16u >> division);
    }
    if (!*unit) *unit = 1u;
    if (*elapsed > *duration) *elapsed = *duration;
}

/* A note recorded while playing has just been heard live. When it was
 * quantised forward onto a step the playhead has not reached in this pass
 * (at most half a loop ahead), skip that step's next firing once so the
 * note does not attack twice. */
BR_COLD_SIZE BR_AUDIO_API void br_engine_record_skip(uint32_t part, uint32_t step, uint32_t lane)
{
    uint32_t length, next;
    if (!br_playing || part >= BR_PARTS || br_loop_on[part]) return;
    length = br_bound(BR_PLAY_FIELD(part, length), BR_STEPS);
    if (step >= length) return;
    next = br_seq_next[part] < length ? br_seq_next[part] : 0u;
    if (2u * ((step + length - next) % length + 1u) > length) return;
    if (br_is_kit(br_cached_sound[part].preset)) {
        if (lane >= BR_DRUM_LANES) return;
        part = BR_SYNTH_PARTS + lane;
    }
    br_seq_skip[part] = (uint8_t)(step + 1u);
}

/* The tempo was turned while playing (internal clock): the step each track is in, and what waits inside it, take the
 * new tempo at once, as the beat clock does. A long step that kept its old length left its track behind the others
 * for good. Steps are rounded down and gates up: a note held to the step's edge still reaches it. */
static uint32_t br_seq_at_tempo(uint32_t frames, uint32_t quarter, uint32_t was)
{
    uint32_t at = (uint32_t)((uint64_t)frames * quarter / was);
    return frames && !at ? 1u : at;
}
BR_POLY_COLD static void br_seq_retime(uint32_t quarter, uint32_t was)
{
    for (uint32_t p = 0u; p < BR_PARTS; ++p) {
        uint64_t left = ((uint64_t)br_seq_frames[p] << 10u) * quarter / was;
        br_seq_carry[p] = (uint32_t)(left & 1023u) + br_seq_at_tempo(br_seq_carry[p], quarter, was);
        br_seq_frames[p] = br_seq_at_tempo(br_seq_frames[p], quarter, was);
        br_seq_gate_frames[p] = (uint32_t)(((uint64_t)br_seq_gate_frames[p] * quarter + was - 1u) / was);
        br_seq_current_duration[p] = br_seq_at_tempo(br_seq_current_duration[p], quarter, was);
        br_seq_micro_unit[p] = br_seq_at_tempo(br_seq_micro_unit[p], quarter, was);
        for (uint32_t bits = br_micro_active[p]; bits; bits &= bits - 1u) {
            br_micro_event_t *event = &br_micro_event[p][__builtin_ctz(bits)];
            event->remaining = br_seq_at_tempo(event->remaining, quarter, was);
        }
    }
    for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane) {
        br_retrig[lane].remaining = br_seq_at_tempo(br_retrig[lane].remaining, quarter, was);
        br_retrig[lane].interval = br_seq_at_tempo(br_retrig[lane].interval, quarter, was);
    }
}
static void br_seq_follow_tempo(void)
{
    uint32_t quarter = br_tempo_quarter_frames();
    if (!br_playing && br_midi_paused) return;      /* taken when it goes on */
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_midi_clock_enabled || br_clock_experiment.enabled) quarter = 0u;
#endif
    if (br_playing && quarter && br_seq_quarter && quarter != br_seq_quarter) br_seq_retime(quarter, br_seq_quarter);
    br_seq_quarter = quarter;
}

BR_POLY_COLD static void br_seq_process(uint32_t p, uint32_t n)
{
    uint32_t remaining = n;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if ((br_clock_experiment.pulse_tracks & (1u << p)) && br_playing && br_seq_frames[p])
        remaining = br_clock_step_frames(p, n);
#endif
    if (!remaining) return;
    if (!br_playing && br_midi_paused) return;
    if (!br_playing) {
        br_loop_on[p] = 0u;
        if (br_seq_note[p] != 255u) br_seq_note_expire(p);
        br_seq_frames[p] = 0u;
        br_seq_gate_frames[p] = 0u;
        br_seq_carry[p] = 0u;
        br_seq_started[p] = 0u;
        br_micro_active[p] = 0u;
        if (p == BR_DRUM_PART) memset(br_retrig, 0, sizeof br_retrig);
        return;
    }
    /* Sequencing runs before source rendering. A very short gate that lands
     * inside this block must survive until this block has rendered once. */
    if (br_seq_deferred_off[p])
        br_seq_note_expire(p);
    /* A synth with no pending trigger and no step or gate edge to process
     * advances by one block. Keep the record-position publication below. */
    if (p != BR_DRUM_PART && br_seq_frames[p] >= remaining && !br_micro_active[p] &&
        (br_seq_gate_frames[p] > remaining || (!br_seq_gate_frames[p] && br_seq_note[p] == 255u))) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        br_clock_experiment.block_offset = 0u;
#endif
        br_seq_frames[p] -= remaining;
        if (br_seq_gate_frames[p]) br_seq_gate_frames[p] -= remaining;
        remaining = 0u;
    }
    while (remaining) {
        uint32_t span;
#if (defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK) || BR_MIDI_SEQ_OUT
        /* The first step's countdown can run faster than the local tempo.
         * MIDI timestamps and the planner offset stay inside this block. */
        uint32_t offset = n > remaining ? n - remaining : 0u;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        br_clock_experiment.block_offset = offset;
#endif
        BR_MIDI_OUT_AT(offset);
#endif
        if (!br_seq_frames[p]) br_seq_step(p);
        uint32_t next_micro = br_micro_due(p);
        if (p == BR_DRUM_PART) {
            for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane) {
                br_retrig_t *r = &br_retrig[lane];
                if (r->count &&
                    (BR_PLAY_META(kit_retrig, r->step, lane) != r->setting ||
                     !(BR_STEP_HIT(BR_PLAY_STEP(p, r->step)) & (1u << lane))))
                    memset(r, 0, sizeof *r);
                if (r->count && !r->remaining) {
                    r->pending = 1u;
                    --r->count;
                    r->remaining = r->interval;
                }
            }
        }
        /* A tied note may meet its deadline exactly on the next step edge.
         * The new step gets first chance to extend it; an empty/failed step
         * then expires it immediately at that same edge. */
        if (!br_seq_gate_frames[p] && br_seq_note[p] != 255u &&
            !br_seq_deferred_off[p])
            br_seq_note_expire(p);
        span = remaining < br_seq_frames[p] ? remaining : br_seq_frames[p];
        if (br_seq_gate_frames[p] && br_seq_gate_frames[p] < span)
            span = br_seq_gate_frames[p];
        if (next_micro < span) span = next_micro;
        if (p == BR_DRUM_PART)
            for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
                if (br_retrig[lane].count && br_retrig[lane].remaining < span)
                    span = br_retrig[lane].remaining;
        if (!span) {
            if (br_seq_gate_frames[p] == 0u && br_seq_note[p] != 255u)
                br_seq_note_expire(p);
            else br_seq_step(p);
            continue;
        }
        br_seq_frames[p] -= span;
        for (uint32_t bits = br_micro_active[p]; bits; bits &= bits - 1u)
            br_micro_event[p][__builtin_ctz(bits)].remaining -= span;
        if (p == BR_DRUM_PART)
            for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
                if (br_retrig[lane].count) br_retrig[lane].remaining -= span;
        if (br_seq_gate_frames[p]) br_seq_gate_frames[p] -= span;
        remaining -= span;
        if (!br_seq_gate_frames[p] && br_seq_note[p] != 255u &&
            br_seq_frames[p] != 0u) br_seq_deferred_off[p] = 1u;
    }
    if (p == BR_DRUM_PART)
        for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane) {
            br_retrig_t *r = &br_retrig[lane];
            if (r->pending) {
                r->pending = 0u;
                br_seq_lane_gate_frames[p][lane] = r->gate;
                br_start_sequence_kit_voice(p, lane, r->voice, r->velocity, r->pitch);
            }
        }
    BR_MIDI_OUT_AT(0u);
    br_record_position[p].revision++; RING_PUBLISH();
    br_record_position[p].step = br_step_pos[p];
    br_record_position[p].duration = br_seq_current_duration[p];
    br_record_position[p].elapsed = br_seq_current_duration[p] - br_seq_frames[p];
    br_record_position[p].unit = br_seq_micro_unit[p];
    RING_PUBLISH(); br_record_position[p].revision++;
}

static void br_env_advance(br_env_t *e)
{
    if (e->stage == BR_ENV_ATTACK) {
        e->pos += e->attack_step;
        if (e->pos >= 32767u << 16) {
            e->pos = BR_ENV_POS_TOP; e->amp = 32767u; e->stage = BR_ENV_DECAY;
        } else e->amp = e->pos >> 16;
    } else if (e->stage == BR_ENV_DECAY) {
        e->pos -= e->decay_step;
        if ((int32_t)e->pos <= (int32_t)e->decay_target) {
            e->pos = e->decay_target; e->amp = e->sustain; e->stage = BR_ENV_SUSTAIN;
        } else e->amp = br_env_level(e->pos);
    } else if (e->stage == BR_ENV_RELEASE) {
        e->pos -= e->release_step;
        if ((int32_t)e->pos <= 0) { e->pos = e->amp = 0u; e->stage = BR_ENV_OFF; }
        else e->amp = br_env_level(e->pos);
    }
    if (e->lpg_gate_remaining && e->stage != BR_ENV_RELEASE && e->stage != BR_ENV_OFF &&
        !--e->lpg_gate_remaining) {
        e->stage = BR_ENV_RELEASE;
        e->release_start = e->amp;
        br_env_set_release(e);
    }
}

/* A full run within decay or release needs only the position and its
 * constant decrement. Leave the target sample and any timed gate to
 * br_env_advance. The full product matters on very short envelopes. */
static inline uint32_t br_env_fall_step(const br_env_t *e, uint32_t count)
{
    uint32_t step, target;
    if (e->lpg_gate_remaining) return 0u;
    if (e->stage == BR_ENV_DECAY) {
        step = e->decay_step;
        target = e->decay_target;
    } else if (e->stage == BR_ENV_RELEASE) {
        step = e->release_step;
        target = 0u;
    } else return 0u;
    return e->pos > target && (uint64_t)step * count < e->pos - target ? step : 0u;
}

static inline uint32_t br_env_level_gain(uint32_t velocity, uint32_t level, uint32_t calibration)
{
    uint32_t gain = velocity * level;
    return calibration == 64u ? gain : (gain * calibration + 32u) >> 6;
}

static inline uint32_t br_env_advance_velocity_gain(br_env_t *e)
{
    if (e->velocity_gain_ramp_left) {
        if (e->velocity_gain_ramp_left == 1u)
            e->velocity_gain_q15 = e->velocity_gain_target_q15;
        else
            e->velocity_gain_q15 = (uint32_t)(
                (int32_t)e->velocity_gain_q15 + e->velocity_gain_step);
        --e->velocity_gain_ramp_left;
    }
    return e->velocity_gain_q15;
}

/* Number of samples strictly before the next boundary. Leave the sample
 * reaching the target to br_env_advance, even for an exact multiple. */
static inline uint32_t br_env_before_edge(uint32_t distance, uint32_t step, uint32_t left)
{
    if (!distance || !step) return 0u;
    uint32_t count = (distance - 1u) / step;
    return count < left ? count : left;
}

/* This path runs only while a pitched velocity change is slewing. Keeping it
 * out of the two source-mode branches avoids duplicating its code in XIP. */
static __attribute__((noinline)) int32_t br_env_render_velocity_ramp(
    br_env_t *e, int32_t *row, uint32_t count, uint32_t level,
    uint32_t calibration_q6)
{
    uint32_t i;
    int32_t osc_sum = 0;
    uint32_t level_q15 = level == 127u ? 32768u :
        br_scale_7bit_q15_exact(level);
    if (calibration_q6 != 64u)
        level_q15 = (level_q15 * calibration_q6 + 32u) >> 6;
    /* A retrigger starts an attack, which can end before the velocity
     * slew. Leave the target sample and any timed gate to br_env_advance. */
    const uint32_t top = 32767u << 16;
    uint32_t attack_count = e->stage == BR_ENV_ATTACK && !e->lpg_gate_remaining && e->pos < top ?
        br_env_before_edge(top - e->pos, e->attack_step, count) : 0u;
    for (i = 0; i < count; ++i) {
        int32_t sample = row[i];
        int32_t envelope_sample;
        int32_t velocity_gain_q15, ramp_gain_q15;
        if (i < attack_count) {
            e->pos += e->attack_step;
            e->amp = e->pos >> 16;
        } else {
            br_env_advance(e);
        }
        /* Calibration can push both products past int32_t. Truncate
         * the two wide products toward zero independently. */
        velocity_gain_q15 = (int32_t)br_env_advance_velocity_gain(e);
        ramp_gain_q15 = (int32_t)((int64_t)velocity_gain_q15 * (int32_t)level_q15 / 32768);
        envelope_sample = (sample * (int32_t)e->amp) >> 15;
        row[i] = (int32_t)((int64_t)envelope_sample * ramp_gain_q15 / 32768);
        osc_sum += sample;
    }
    return osc_sum;
}

BR_POLY_COLD static void br_env_refresh(br_env_t *e, const br_sound_t *s, uint32_t keep_amp)
{
    uint32_t release_changed = 0u;
    if (!s->amp_mode) e->lpg_gate_remaining = 0u;
    uint32_t curve_key = br_env_curve_control_key(s);
    if (curve_key != e->level) {
        uint32_t attack = br_time_samples(s->attack, 0u);
        uint32_t decay = br_time_samples(s->decay, 1u);
        uint32_t release = s->amp_mode ? br_lpg_release_samples() : br_time_samples(s->release, 1u);
        uint32_t sustain = br_q15(s->sustain);
        /* Live modulation still takes effect on this block. Stable
         * parameters do not need three duration calculations per block. */
        if (e->attack != attack) {
            e->attack = attack;
            e->attack_step = (((32767u - (keep_amp ? e->amp : 0u)) << 16) +
                              attack - 1u) / attack;
        }
        if (e->decay != decay || e->sustain != sustain) {
            e->decay = decay;
            e->sustain = sustain;
            br_env_set_decay(e);
        }
        release_changed = e->release != release;
        e->release = release;
        e->level = curve_key;
    }
    /* Release can be initiated without changing a live curve control. */
    if (e->stage == BR_ENV_RELEASE &&
        (release_changed || e->release_step_start != e->release_start))
        br_env_set_release(e);
}

#if defined(BR_SPLIT_AUDIO)
/* Whole-unit polyphony is gone (owner, 7 Dec 2026: polyphony comes from the voice load balancer alone, with no
 * rule by mode or by input). A POLY track's held notes get voices of their own (br_chord_live_on) in every
 * mode, as many as the load allows. */
volatile uint8_t br_poly_user_off;
#if BR_CHORD_VOICE
static uint32_t br_chord_live_ok(uint32_t p);
#endif
/* 1: held notes on synth track `part` get voices of their own without whole-unit polyphony (the sequencer
 * plays, ...): the track is POLY and its engine can run as a chord voice. Each note still needs load room. */
BR_COLD_SIZE BR_AUDIO_API uint32_t br_poly_live_ready(uint32_t part)
{
#if BR_CHORD_VOICE
    return br_chord_live_ok(part);
#else
    (void)part; return 0u;
#endif
}
#endif
#ifndef BR_POLY_STANDARD_GRAPH
#define BR_POLY_STANDARD_GRAPH 1
#endif

BR_AUDIO_API __attribute__((minsize, noinline)) void br_engine_init(void)
{
    uint32_t p, i;
    memset(br_level_slew, 0, sizeof br_level_slew);
    memset(br_level_block, 0, sizeof br_level_block);
    memset(br_mono_glide, 0, sizeof br_mono_glide);
    memset(br_mono_lpg, 0, sizeof br_mono_lpg);
#if BR_CHORD_VOICE
    br_chord_voice_init();
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    br_audio_fixed8_foreground_invalidate();
#endif
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    PLAITS_STATE_ABI_GUARD();
#endif
    br_event_read = br_event_write = br_dropped_events = br_panic_parts = 0;
    memset(br_note_held_off, 0, sizeof br_note_held_off);
    br_note_hurry = 0u;
    memset(br_live_count, 0, sizeof br_live_count);
    br_deferred_start_reset();
    br_arp_reset();
    br_midi_out_owe_all();
    br_ready = 0;
    br_audio_source_fx_fusion_active = 0u;
#ifdef BR_SPLIT_AUDIO
    br_engine_pipeline_reset();
#endif
    br_transport_prev = 0;
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    memset(&br_clock_experiment, 0, sizeof br_clock_experiment);
    br_midi_clock_active = br_clock_source_prev = 0u;
    ++br_midi_clock_generation;
    br_clock_generation_seen = br_midi_clock_generation;
#endif
    br_midi_paused = br_midi_transport_overflow = br_song_midi = br_song_wait = 0u;
    memset(br_midi_paused_velocity, 0, sizeof br_midi_paused_velocity);
    memset(br_retrig, 0, sizeof br_retrig);
    br_seq_sounded = 0u;
    br_metro_frames = 0u;
    br_global_beat = 0u;
    br_transport_phase = 0u;
    br_playing = 0;
    for (p = 0; p < BR_PARTS; ++p) {
        br_mode[p] = 0;
        br_active_preset[p] = 255u;
        br_env[p].stage = BR_ENV_OFF;
        br_env[p].amp = br_env[p].release_start = 0;
        br_env[p].velocity = br_env[p].note = 0;
        br_env[p].velocity_gain_q15 = br_env[p].velocity_gain_target_q15 = 0u;
        br_env[p].velocity_gain_ramp_left = 0u;
        br_env[p].velocity_gain_step = 0;
        br_env[p].level = br_env[p].attack = br_env[p].decay = 0;
        br_env[p].release = br_env[p].sustain = 0;
        br_filter_init(&br_filter[p]);
        br_mod_init(&br_mod_state[p], 0x4D4F4400u + p);
        br_active_raw_note[p] = br_active_dsp_note[p] = 255u;
        br_seq_frames[p] = br_seq_gate_frames[p] = 0; br_seq_carry[p] = 0u;
        br_seq_note[p] = 255u; br_seq_tie[p] = 0; br_seq_next[p] = 0;
        br_seq_deferred_off[p] = 0u;
        br_seq_clock[p] = 0u;
        br_seq_started[p] = 0u;
        br_micro_active[p] = 0u;
        memset(&br_record_position[p], 0, sizeof br_record_position[p]);
        br_seq_current_duration[p] = br_seq_micro_unit[p] = 0u;
        for (i = 0u; i < BR_DRUM_LANES; ++i)
            br_seq_lane_gate_frames[p][i] = 0u;
        br_step_pos[p] = 0;
        br_cached_revision[p] = 0xFFFFFFFFu;
        br_cached_mod_inactive[p] = 0u;
        br_effective_valid[p] = 0u;
        br_send_ready[p] = 0u;
        for (i = 0; i < BR_DRUM_LANES; ++i) {
            br_cached_lane[p][i] = 127u;
        }
        br_preset_sound(br_part[p].sound.preset, &br_cached_sound[p]);
        br_snapshot(p);
        br_select_mode(p);
        br_build_effective(p);
        br_quiet_part[p] = 1u;
    }
    for (i = 0u; i < BR_SEQ_TRACKS; ++i) {
        br_seq_cycle[i] = 0u;
        br_seq_skip[i] = 0u;
        br_seq_rng[i] = 0x4D595DF4u ^ (i * 0x9E3779B9u);
        br_seq_prev_condition_valid[i] = 0u;
        br_seq_prev_condition_result[i] = 0u;
    }
    br_snapshot_source_compressor();
    br_ready = 1u;
}

/* ---- Punch echo's delay line. Of the punch effects only ECHO needs memory: one delay line. With the global
 * delay it may be any line but the shared delay's (line 0), the highest first: the chord voices take theirs
 * from the lowest, so the two meet last. With a delay per track it is the line of the last track with no
 * delay send, as before. The line is the echo's from the block it is given to the block the echo ends; the
 * other lines stay with the chord voices, and LOOP, FILTER and TREM take nothing from them. */
#if BR_CHORD_VOICE
static uint8_t br_chord_echo_want;        /* the echo is held and chord voices have every line it may use */
#endif
static uint32_t br_punch_echo_lines(void)
{
#if BR_FX_GLOBAL_DELAY
    return ((1u << BR_PARTS) - 1u) & ~1u;
#else
    uint32_t p = BR_PARTS;
    while (p-- > 1u && br_part[p].sound.delay) {}
    return 1u << p;
#endif
}
/* After the block's effects, while ECHO is held and has no line yet: its line, or 0 when chord voices hold
 * every one it may use. Then the balancer gives one up before the next block's jobs (br_chord_echo_give) and
 * the echo starts a block or two after the press. */
BR_COLD_SIZE BR_AUDIO_API int16_t *br_engine_punch_echo_line(uint32_t *samples)
{
    int16_t *line = br_fx_echo_line(br_punch_echo_lines(), samples);
#if BR_CHORD_VOICE
    br_chord_echo_want = !line;
#endif
    return line;
}
/* The echo ended, its line zeroed (br_punch_process): the line may be lent again. */
BR_COLD_SIZE BR_AUDIO_API void br_engine_punch_echo_end(void)
{
#if BR_CHORD_VOICE
    br_chord_echo_want = 0u;
#endif
    br_fx_echo_release();
}

#if BR_CHORD_VOICE
/* ---- Chord voices. Up to seven extra Plaits voices are shared between live input and the
 * other notes of chord steps (instrument.h BR_STEP_CHORD_MASK).
 *  - voice 0: fixed state in .bss, working space in NOINIT after every retained record (app.ld);
 *  - voice 1: fixed state in .bss, working space lent by a synth track (below);
 *  - voice 2: fixed state and working space each lent by a synth track;
 *  - voices 3 to 6: a whole delay line each (T1, T2, T3, drums; instrument_fx.c br_fx_delay_lend). First a
 *    delay that plays nothing (send 0, line empty: no sound changes), kept between chords while it stays
 *    unused; then, ahead of cutting any played note, a playing delay in the order T3,
 *    T2, T1 (never the drums'), whose echo stops until its voice ends. A delay voice starts 3 blocks after
 *    its line is lent (a job of the previous block may still be running the delay).
 * A synth track lends the upper 8 KB of its 16 KB Plaits working space when its sounding and selected
 * models both fit in 8 KB (every engine except SPEECH, PARTICLES and STRING). The check
 * before the block's jobs (br_chord_voice_audit) stops a voice at once if its lender stops lending or
 * its lender's state was rebuilt (br_dsp_generation), before the lender renders again.
 * Each voice plays the track's sound, starts after its step (the n-th extra note at least n blocks later)
 * and, when it starts cold, takes a block of its own in the same
 * one-cold-start-per-block budget as the tracks' own notes (br_start_next_free), so start-up costs never
 * pile into one block. Cold is the tracks' own rule: a state not built yet, or one silent for
 * plaits_quiet_long (idle voices keep counting, br_chord_voice_audit). It ends with the step's note or
 * when the track stops; if the step's note ends before the voice has started, it still plays, for as
 * long as the note lasted, unless the track stops or its next step starts first.
 * It is mixed after the track's own envelope (br_engine_post_part_row): level, filter and effects
 * are shared. Priority: each track's 2nd note (T1, T2, T3), then 3rd notes, then
 * 4th; a request takes a voice whose memory changes no sound, else a playing delay, else a voice whose
 * envelope has ended and that only waits out its engine's quiet time (nobody hears it), else a releasing
 * voice, else a sounding one of lower priority. SPEECH, PARTICLES and STRING need 16 KB of working space
 * and play on delay voices only, the whole line each ("Voice memory by need", br_chord_bind_delay); such a
 * note takes only a voice with that much. A voice taken while it sounds goes on as a releasing
 * tail on its old track until the block its new note starts in (no silent gap).
 * New voices start only while the foreground's load room (br_chord_voice_room, instrument.h) allows. The
 * room is a reading of blocks already rendered, so (7 Dec 2026, after the SMK-37 Pro gave out six voices at
 * a shared START on an idle reading and overran for as long as they were held):
 *  - the notes of a played chord start a block apart, as a step chord's do (they started together);
 *  - a voice that takes new room (a fresh one, not one taken from a voice already sounding) is checked
 *    against the room again when its block comes. The fresh voices that have started and are not in a
 *    reading yet count against the room, then and when a voice is asked for: a voice is in a reading once
 *    a new one has come BR_CHORD_FRESH_SEEN blocks after its start. Without room it waits; after
 *    BR_CHORD_FRESH_WAIT blocks a step's note is given up, a played note goes to the track's own voice as
 *    it does when there is no room at all. (A voice whose memory was a playing delay starts regardless:
 *    the echo it cost is gone already.)
 *  - a way out: when a block has run over, one chord voice goes. One that only rings on unheard first,
 *    at once; else a releasing one, else the highest rank, the oldest of equals, faded out within a
 *    block. At least BR_CHORD_SHED_WAIT blocks pass before the next, and no fresh voice starts in them;
 *    an overrun counted in them is the same overload and lets no other go. The tracks' own voices are
 *    never taken. */
#define BR_CHORD_VOICES 7u
#define BR_CHORD_FRESH_SEEN 2u         /* blocks until a started voice is in the load reading */
#define BR_CHORD_FRESH_WAIT 8u         /* blocks a fresh voice waits for room before it is given up */
#define BR_CHORD_SHED_WAIT 4u          /* blocks between two voices faded out */
#define BR_CHORD_DELAY_VOICE 3u        /* voices 3..6: the delay lines of parts 0..3 */
#define BR_CHORD_ARENA_BYTES 8192u
typedef struct {
    uint8_t *header, *arena;
    br_env_t env;
    int32_t lpg;
    uint32_t gen_header, gen_arena;          /* lenders' br_dsp_generation when bound */
    uint8_t part, root, note, velocity, rank, pending, gate, model;   /* part 255: idle; model 255: not built */
    uint8_t go;                              /* its start block has come (set by the audit) */
    uint8_t fresh;                           /* 1..254: waiting on room it has yet to take, for that many blocks;
                                              * 255: started on it at `due`, not in a load reading yet */
    uint8_t shed;                            /* being faded out: idle at the end of the block */
    uint32_t due;                            /* the block it starts in (br_start_half count); then the one it started in */
    uint8_t lend_header, lend_arena;         /* lending track, 255 = own memory */
    uint8_t lend_delay, delay_in_use;        /* delay line held (part, 255 none); taken while playing */
    uint8_t start;                           /* the engine its waiting note starts on, fixed by the audit in the
                                              * block the note was asked (br_chord_start_model); 255: not yet */
    uint8_t head;                            /* a delay voice with 16 KB of working space: its whole line, and
                                              * its header in a piece of voices 0 and 1 (1 br_chord_header0,
                                              * 2 br_chord_header1, 3 br_chord_arena0); 0: the usual 8 KB */
    uint8_t channel;                         /* MPE: the MIDI channel that played its note (0 none) */
    uint8_t tail_part, tail_note;            /* taken while sounding: the track and note it still plays, releasing,
                                              * until its new note starts (255 none) */
    uint8_t late_off;                        /* its step's note has ended: it ends `hold` blocks after its start */
    uint32_t asked, hold;                    /* the block it was requested in; how long the step's note lasted */
} br_chord_voice_t;
/* Only the two dedicated headers cost BSS. The linked Plaits state takes
 * 3992 bytes on both units. tools/build.py checks its actual size against
 * both arrays. Keep the package's larger spacing inside borrowed lines. */
#if defined(BR_INSTRUMENT_BUILD) && defined(FM1_DEVICE)
#define BR_CHORD_HEADER_BYTES 4096u
#else
#define BR_CHORD_HEADER_BYTES PLAITS_SPLIT_HEADER_BYTES
#endif
_Static_assert(BR_CHORD_HEADER_BYTES <= PLAITS_SPLIT_HEADER_BYTES &&
               PLAITS_SPLIT_HEADER_BYTES <= BR_CHORD_ARENA_BYTES,
               "a chord header must fit every loan and leave half a delay line free");
static uint8_t br_chord_header0[BR_CHORD_HEADER_BYTES] __attribute__((aligned(PLAITS_STATE_ALIGN)));
static uint8_t br_chord_header1[BR_CHORD_HEADER_BYTES] __attribute__((aligned(PLAITS_STATE_ALIGN)));
#if defined(__ELF__) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static uint8_t br_chord_arena0[BR_CHORD_ARENA_BYTES] __attribute__((section(".noinit.chord_voice"), aligned(8)));
#else
static uint8_t br_chord_arena0[BR_CHORD_ARENA_BYTES] __attribute__((aligned(8)));
#endif
static br_chord_voice_t br_chord_voice[BR_CHORD_VOICES];
/* Published by CPU0 before dispatch. The low three bits count the voices
 * rendered on this track this block. Higher bits name the engines present.
 * The count keeps work nonzero even for an invalidated model. */
static uint32_t br_chord_work[BR_PARTS];
static uint32_t br_chord_starts, br_chord_refusals, br_chord_steals, br_chord_kills;  /* tests, diagnostics */
static uint32_t br_chord_live_half;       /* the block br_chord_live_k counts in */
static uint8_t br_chord_live_k[BR_SYNTH_PARTS];   /* played notes given a chord voice in that block, per track */
static uint8_t br_chord_shed_wait;        /* blocks until another voice may be faded out, or a fresh one start */
static uint8_t br_chord_overruns_seen;    /* the room word's overrun count last acted on */
static uint16_t br_chord_room_stamp;      /* the room word's stamp at the last block */

/* Fresh voices whose cost no load reading shows yet: the started ones and, with `waiting`, the ones still
 * waiting for their start. */
static uint32_t br_chord_fresh_unseen(uint32_t waiting)
{
    uint32_t v, n = 0u;
#if BR_POLY_SIZE_CONSTRAINED && defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for (v = 0u; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part != 255u && c->fresh) n += c->fresh == 255u ? 1u : waiting;
    }
    return n;
}

/* The working space one note on `model` needs, whatever its track: 2 16 KB (SPEECH, PARTICLES, STRING), 1 the
 * usual 8 KB. A sounding voice is judged by this and its own engine, since it keeps that engine. */
static uint32_t br_chord_model_size(uint32_t model)
{
    return model == 15u || model == 18u || model == 19u ? 2u : 1u;
}
/* The working space a chord voice of part p needs for `model`: 0 no such engine; 1 the usual 8 KB; 2 16 KB:
 * SPEECH, PARTICLES and STRING (they take 14.7 to 16.4 KB, every other engine 5.6 KB or less),
 * and every engine on a track with MODEL modulation, which may become any of
 * them at any block. */
static uint32_t br_chord_model_ok(uint32_t p, uint32_t model)
{
    uint32_t need = br_chord_model_size(model);
    if (model >= BR_PLAITS_MODEL_COUNT) return 0u;
#if BR_MODEL_MOD
    {
        const br_mod_config_t *m = &br_cached_mod[p];
        if (m->target == BR_TARGET_MODEL && m->amount) return 2u;
        for (uint32_t i = 0u; i < BR_LFOS; ++i)
            if (m->lfo[i].target == BR_TARGET_MODEL && m->lfo[i].depth) return 2u;
        for (uint32_t i = 0u; i < BR_EFFECTIVE_ROUTES; ++i)
            if (m->route[i].enabled && m->route[i].target == BR_TARGET_MODEL && m->route[i].amount) return 2u;
    }
#else
    (void)p;
#endif
    return need;
}


#if BR_COLD_SYNTH_PAIR
/* Run after all events and sequencer lanes, before their modulation and voice audit. At room 7
 * the measured load is at most 44k ticks. Two historical 30k cold starts would leave 35k of
 * the 139k half. This estimate only applies to paired starts on three light
 * models with no engine switching, from silence, with no competing starts or extra voices. */
BR_POLY_COLD static void br_try_cold_pair(void)
{
    uint32_t first = br_pair_first, second = BR_SYNTH_PARTS, third = BR_SYNTH_PARTS;
    uint32_t count = br_start_next_free - br_start_half;
    if (first >= BR_SYNTH_PARTS || count < 2u || count > 3u) return;
    uint32_t word = br_chord_voice_room, stamp = word >> 16;
    /* Foreground stamps are milliseconds modulo 32768 with the top bit set. Require two
     * readings in consecutive blocks. A host's unstamped default cannot authorize a pair. */
    if ((word & 255u) != 7u || (uint8_t)(word >> 8) != br_chord_overruns_seen ||
        !stamp || !br_chord_room_stamp || ((stamp - br_chord_room_stamp - 1u) & 0x7fffu) >= 10u ||
        br_chord_shed_wait || br_kit_start_open || !br_quiet_part[BR_DRUM_PART]) return;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (br_audio_source_worker_fault) return;
#endif
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v)
        if (br_chord_voice[v].part != 255u || br_chord_voice[v].tail_part != 255u) return;
    for (uint32_t p = 0u; p < BR_SYNTH_PARTS; ++p) {
        const br_deferred_start_t *d = &br_deferred_start[p];
        if (!br_quiet_part[p]) return;
        if (p != first) {
            if (br_model_note[p]) return;   /* a release or retrigger already flushed this start */
            if (!d->valid) continue;
            if (d->due == br_start_half + 1u) second = p;
            if (d->due == br_start_half + 2u) third = p;
        }
        uint32_t preset = br_cached_sound[p].preset, model = preset - BR_FIRST_PLAITS;
        if ((model != 0u && model != 9u && model != 17u) ||
            preset != br_effective_sound[p].preset || br_chord_model_ok(p, model) != 1u ||
            plaits_active_engine(br_dsp[p].plaits) != (int32_t)model) return;
    }
    /* Only a complete run of two or three own voices can be compacted. The third still
     * has its own half, and the next reservation follows it exactly as before. */
    if (second == BR_SYNTH_PARTS || (count == 3u && third == BR_SYNTH_PARTS)) return;
    br_deferred_start_flush(second);
    if (third < BR_SYNTH_PARTS) --br_deferred_start[third].due;
    --br_start_next_free;
}
#endif

/* Whether synth track p's upper working-space half is free to lend now. */
static uint32_t br_chord_lender(uint32_t p)
{
    return p < BR_SYNTH_PARTS && br_mode[p] == 3u && br_active_preset[p] != 255u &&
        br_is_plaits(br_voice_preset(p)) && br_is_plaits(br_cached_sound[p].preset) &&
        br_chord_model_ok(p, br_voice_preset(p) - BR_FIRST_PLAITS) == 1u &&
        br_chord_model_ok(p, br_cached_sound[p].preset - BR_FIRST_PLAITS) == 1u;
}
static uint8_t *br_chord_lent(uint32_t p)
{
    return br_dsp[p].plaits + plaits_state_header_bytes + BR_CHORD_ARENA_BYTES;
}
static uint32_t br_chord_lent_by_other(uint32_t p, const br_chord_voice_t *self)
{
    /* Only voices 1 and 2 can use a track's memory. */
    for (uint32_t v = 1u; v < BR_CHORD_DELAY_VOICE; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        if (c != self && c->part != 255u && (c->lend_header == p || c->lend_arena == p)) return 1u;
    }
    return 0u;
}

static void br_chord_kill(br_chord_voice_t *c)
{
    c->part = c->tail_part = 255u; c->pending = 0u; c->go = 0u; c->late_off = 0u; c->env.stage = BR_ENV_OFF;
    c->fresh = c->shed = 0u;
    c->model = 255u;                          /* rebuilt before its next note */
    if (c->lend_delay == 255u) { c->lend_header = c->lend_arena = 255u; c->header = c->arena = 0; }
    ++br_chord_kills;                         /* a delay line goes back at the next audit */
}

/* An idle voice 0..2 keeps its built state between notes, part of it in memory a track lent. Once that
 * memory may have been written by anyone else, the state is void: forget it, so the next note rebuilds. */
static void br_chord_forget(br_chord_voice_t *c)
{
    c->model = 255u;
    c->lend_header = c->lend_arena = 255u; c->header = c->arena = 0;
}

/* A sounding voice's note ends: its envelope releases, as the track's own note does. */
static void br_chord_voice_off(br_chord_voice_t *c)
{
    if (c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE) {
        c->env.stage = BR_ENV_RELEASE;
        c->env.release_start = c->env.amp;
    }
    if (!c->gate && c->model != 255u) plaits_note_off(c->header, 128u);
}

/* A voice's waiting note is given up. A voice taken while it sounded goes back to the tail it still
 * plays, with no step note to end it and the lowest priority. */
static void br_chord_voice_unask(br_chord_voice_t *c)
{
    c->pending = c->go = c->late_off = 0u; c->fresh = 0u;
    if (c->tail_part != 255u) {
        c->part = c->tail_part; c->note = c->tail_note; c->root = 255u; c->rank = 255u; c->tail_part = 255u;
    } else c->part = 255u;
}

/* Whether a delay ring currently has a send requesting its return. The
 * global ring is 0; the remaining rings no longer serve individual sends. */
static uint32_t br_chord_delay_send_requested(uint32_t q)
{
#if BR_FX_GLOBAL_DELAY
    if (q == 0u) {
        for (uint32_t p = 0u; p < BR_PARTS; ++p)
            if (br_effective_sound[p].delay) return 1u;
    }
    return 0u;
#else
    return q < BR_PARTS && br_effective_sound[q].delay;
#endif
}

/* ---- Voice memory by need. A voice is two pieces, a header and a working space,
 * and they need not lie together. A delay line (16,384 B) holds both for an 8 KB engine. SPEECH, PARTICLES and
 * STRING need 16 KB of working space, which is exactly a whole line; such a voice keeps its header in one of
 * the pieces voices 0 and 1 own (their two headers, and voice 0's 8 KB working space, which holds a header
 * too), so up to three of them play with no track lending anything. A piece is lent only while its owner is
 * idle, and the owner takes it back from an idle borrower (br_chord_own_pieces). */
static uint8_t *br_chord_head_piece(uint32_t head)
{
    return head == 1u ? br_chord_header0 : head == 2u ? br_chord_header1 : br_chord_arena0;
}
/* A delay voice's line serves an 8 KB engine (again): header and working space both in the line. */
static void br_chord_line_small(br_chord_voice_t *c, uint8_t *line)
{
    c->header = line; c->arena = line + PLAITS_SPLIT_HEADER_BYTES;
    c->head = 0u; c->model = 255u;
}
/* A header piece for a 16 KB voice: one of voice 0's first (both of its pieces go before voice 1 loses its
 * header), from an idle owner. 0: none free. `self` keeps the one it has. */
static uint32_t br_chord_head_free(const br_chord_voice_t *self)
{
    static const uint8_t order[3] = {1u, 3u, 2u};
    if (self->head) return self->head;
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t head = order[i], taken = 0u;
        if (br_chord_voice[head == 2u ? 1u : 0u].part != 255u) continue;
        for (uint32_t w = BR_CHORD_DELAY_VOICE; w < BR_CHORD_VOICES; ++w) taken |= br_chord_voice[w].head == head;
        if (!taken) return head;
    }
    return 0u;
}
/* Voice v (0 or 1) is about to use its own pieces: 1 if no sounding or waiting 16 KB voice has one. An idle
 * one gives it back and its line serves an 8 KB engine again. */
static uint32_t br_chord_own_pieces(uint32_t v)
{
    uint32_t w;
    for (w = BR_CHORD_DELAY_VOICE; w < BR_CHORD_VOICES; ++w) {
        const br_chord_voice_t *o = &br_chord_voice[w];
        if (o->head && (o->head == 2u) == (v == 1u) && o->part != 255u) return 0u;
    }
    for (w = BR_CHORD_DELAY_VOICE; w < BR_CHORD_VOICES; ++w) {
        br_chord_voice_t *o = &br_chord_voice[w];
        if (o->head && (o->head == 2u) == (v == 1u)) br_chord_line_small(o, o->arena);
    }
    return 1u;
}

/* Gives an idle delay voice its line. `in_use` 0: only a line that plays nothing (or one it holds already);
 * 1: a playing line. `big`: for a 16 KB engine, the whole line as working space and a header piece
 * (br_chord_head_free); 0 if none is free. Returns 1 when the voice has its memory, and how many blocks it
 * must wait in *wait. */
BR_POLY_COLD static uint32_t br_chord_bind_delay(uint32_t v, uint32_t in_use, uint32_t big, uint32_t *wait)
{
    br_chord_voice_t *c = &br_chord_voice[v];
    uint32_t q = v - BR_CHORD_DELAY_VOICE, head = 0u;
    uint8_t *line;
    if (c->lend_delay == q) {                 /* still held from an earlier chord: ready at once */
        if (in_use || (!c->delay_in_use && br_chord_delay_send_requested(q))) return 0u;
        line = c->head ? c->arena : c->header;
    } else {
#if !BR_FX_GLOBAL_DELAY
        if (in_use && q == BR_DRUM_PART) return 0u;
#endif
        line = 0;
    }
    if (big && !(head = br_chord_head_free(c))) return 0u;
    if (!line) {
        line = br_fx_delay_lend(q, in_use);
        if (!line) return 0u;
        c->lend_delay = (uint8_t)q; c->delay_in_use = (uint8_t)in_use;
        c->head = 0u; c->model = 255u;
        *wait = 2u;
    } else *wait = 0u;
    if (head && c->head != head) {            /* the line becomes a 16 KB working space; the piece's owner
                                               * loses the state it had built there */
        br_chord_voice[head == 2u ? 1u : 0u].model = 255u;
        c->header = br_chord_head_piece(head); c->arena = line;
        c->head = (uint8_t)head; c->model = 255u;
    } else if (!head && (c->head || c->header != line)) br_chord_line_small(c, line);
    return 1u;
}

/* Gives an idle voice 0..2 its memory for a note. Voice v needs v loans from synth tracks. */
BR_POLY_COLD static uint32_t br_chord_bind(uint32_t v)
{
    br_chord_voice_t *c = &br_chord_voice[v];
    uint32_t got[2] = {255u, 255u}, n = 0u, p;
    for (p = 0u; p < BR_SYNTH_PARTS && n < v; ++p)
        if (br_chord_lender(p) && !br_chord_lent_by_other(p, c)) got[n++] = p;
    if (n < v) return 0u;
    if (v < 2u && !br_chord_own_pieces(v)) return 0u;   /* a 16 KB voice plays on this voice's header */
    /* An idle voice that still has built state in the memory this voice now takes loses it. */
    for (uint32_t w = 1u; w < BR_CHORD_DELAY_VOICE; ++w) {
        br_chord_voice_t *o = &br_chord_voice[w];
        if (o == c || o->part != 255u) continue;
        for (uint32_t i = 0u; i < n; ++i)
            if (o->lend_header == got[i] || o->lend_arena == got[i]) { br_chord_forget(o); break; }
    }
    uint8_t lh = v == 2u ? (uint8_t)got[0] : 255u, la = v == 0u ? 255u : (uint8_t)got[v == 2u ? 1u : 0u];
    uint32_t gh = lh != 255u ? br_dsp_generation[lh] : 0u, ga = la != 255u ? br_dsp_generation[la] : 0u;
    if (c->lend_header != lh || c->lend_arena != la || c->gen_header != gh || c->gen_arena != ga) c->model = 255u;
    c->lend_header = lh; c->lend_arena = la; c->gen_header = gh; c->gen_arena = ga;
    c->header = v == 0u ? br_chord_header0 : v == 1u ? br_chord_header1 : br_chord_lent(lh);
    c->arena = v == 0u ? br_chord_arena0 : br_chord_lent(la);
    return 1u;
}

/* A sounding voice goes idle where it stands, its built state kept for its next note. */
static void br_chord_voice_rest(br_chord_voice_t *c)
{
    if (c->model != 255u) plaits_note_off(c->header, 128u);
    c->gate = 0u; c->env.stage = BR_ENV_OFF;
    c->part = 255u; c->shed = 0u; c->fresh = 0u; c->late_off = 0u;
}

/* A played note whose chord voice was given up plays on the track's own voice after all, as it would have
 * with no room when it was struck (br_live_note_on): the newest of the track's own notes. `channel` is the
 * MIDI channel that played it (MPE), which the chord voice carried and the track's voice now reads. */
static void br_live_note_own(uint32_t p, uint32_t note, uint32_t channel)
{
    br_live_note_t *notes = br_live_notes[p], entry;
    uint32_t i, n = br_live_count[p], own = 0u;
    for (i = 0u; i < n && !(notes[i].note == note && (notes[i].velocity & 0x80u)); ++i) {}
    if (i == n) return;                       /* let go meanwhile */
    for (uint32_t j = 0u; j < n; ++j) own |= !(notes[j].velocity & 0x80u);
    entry = notes[i]; entry.velocity &= 0x7fu;
    memmove(&notes[i], &notes[i + 1u], (n - i - 1u) * sizeof *notes);
    notes[n - 1u] = entry;
    br_mpe_track_channel[p] = (uint8_t)channel;
    br_start_note(p, note, entry.velocity, own);
}

/* The voice the balancer gives up first: one nobody hears, then a releasing one, then the lowest priority,
 * the oldest of equals. `lines` 0: among all voices (a block ran over); else among the voices on those delay
 * lines (punch echo needs one, br_chord_echo_give). A waiting or fading voice is never picked. It goes at
 * once if unheard; else its gain runs to nothing over this block of n frames (the envelope's own velocity
 * ramp) and br_chord_voice_mix ends it there. 0: no voice to give up. */
static br_chord_voice_t *br_chord_shed_one(uint32_t lines, uint32_t n)
{
    br_chord_voice_t *pick = 0;
    uint32_t pick_class = 0u;
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        uint32_t class;
        if (c->part == 255u || c->pending || c->shed) continue;
        if (lines && (c->lend_delay == 255u || !(lines & (1u << c->lend_delay)))) continue;
        class = c->env.stage == BR_ENV_OFF ? 3u : c->env.stage == BR_ENV_RELEASE ? 2u : 1u;
        if (!pick || class > pick_class || (class == pick_class && (c->rank > pick->rank ||
            (c->rank == pick->rank && br_start_half - c->asked > br_start_half - pick->asked)))) {
            pick = c; pick_class = class;
        }
    }
    if (!pick || !n) return 0;
    if (pick_class == 3u) br_chord_voice_rest(pick);   /* unheard: nothing to fade */
    else {
        br_env_t *e = &pick->env;
        e->velocity_gain_target_q15 = 0u; e->velocity_gain_ramp_left = n;
        e->velocity_gain_step = -(int32_t)(e->velocity_gain_q15 / n);
        pick->shed = 1u;
    }
    return pick;
}

/* A waiting request was lost, including when a higher-priority note takes
 * its reservation. The latter keeps the voice and any tail it still plays. */
static void br_chord_request_refuse(br_chord_voice_t *c)
{
    /* Only while its key is still down: once let go (late_off), a held note of that pitch is a later strike,
     * with a voice of its own (v1.0.x fab5b48). Covers the audit's give-up and the punch echo's. */
    ++br_chord_refusals;
    if ((c->root & 0x80u) && !c->late_off) br_live_note_own(c->part, c->note, c->channel);
}

BR_POLY_COLD static void br_chord_voice_refuse(br_chord_voice_t *c)
{
    br_chord_request_refuse(c);
    br_chord_voice_unask(c);
}

/* An idle delay voice's line goes back, zeroed; the voice has no memory until it is lent one again. */
static void br_chord_delay_back(br_chord_voice_t *c)
{
    br_fx_delay_unlend(c->lend_delay);
    c->lend_delay = 255u; c->delay_in_use = 0u; c->header = c->arena = 0; c->model = 255u; c->head = 0u;
}

/* Punch echo is held and chord voices have every line it may use (br_engine_punch_echo_line). The echo is one
 * more claim on the balancer's memory, ahead of any note, and takes one line by the balancer's own order
 * (owner, 8 Dec 2026: punch stops polyphony only where it uses a voice's memory, and then through the
 * balancer, not by a rule of its own):
 *  - the line of an idle voice, which changes no sound;
 *  - else a voice still waiting for its start gives its note up (br_chord_voice_refuse);
 *  - else the voice br_chord_shed_one names fades out over this block, and its line goes at the next audit.
 * The line is held for the echo here, so no note takes it first. No other voice is touched. */
BR_COLD_SIZE static void br_chord_echo_give(uint32_t n)
{
    uint32_t lines = br_punch_echo_lines(), samples;
    br_chord_voice_t *idle = 0, *waiting = 0;
    uint32_t fading = 0u;
    for (uint32_t v = BR_CHORD_DELAY_VOICE; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->lend_delay == 255u || !(lines & (1u << c->lend_delay))) continue;
        if (c->part == 255u) idle = c;
        else if (c->shed) fading = 1u;
        else if (c->pending && (!waiting || c->tail_part == 255u)) waiting = c;
    }
    if (!idle && fading) return;                       /* one is fading out already: its line next block */
    if (!idle && waiting && waiting->tail_part == 255u) {
        br_chord_voice_refuse(waiting); ++br_chord_steals; idle = waiting;
    }
    if (!idle) {
        br_chord_voice_t *pick = br_chord_shed_one(lines, n);
        if (!pick && waiting && n) {                   /* only voices taken while sounding: one drops its
                                                        * waiting note and its tail fades */
            br_chord_voice_refuse(waiting);
            pick = br_chord_shed_one(lines, n);
        }
        if (!pick) return;
        ++br_chord_steals;
        if (pick->part != 255u) return;                /* fading: its line at the next audit */
        idle = pick;
    }
    lines = 1u << idle->lend_delay;
    br_chord_delay_back(idle);
    (void)br_fx_echo_line(lines, &samples);
    br_chord_echo_want = 0u;
}

/* The engine a waiting note will start on, read in the block the note was asked, after br_model_mono_limit:
 * a step's chord note takes the engine the track's own voice plays for that step's note, so the chord is one
 * engine (the own voice took the modulated engine in this block, or kept its old one if another track had the
 * turn); a played note takes the engine as MODEL modulation has it now (br_model_next), which the track's own
 * voice, holding an older note, may not play. 255: the track has no Plaits engine. */
BR_POLY_COLD static uint32_t br_chord_start_model(const br_chord_voice_t *c)
{
    uint32_t preset = br_effective_sound[c->part].preset;
    if ((c->root & 0x80u) && c->part < BR_SYNTH_PARTS && br_model_next[c->part] != 255u) preset = br_model_next[c->part];
    return br_is_plaits(preset) ? preset - BR_FIRST_PLAITS : 255u;
}

#if BR_CHORD_WARM_SPARE
/* Worst scene means in the 396 MHz Plaits table: 1,976 ticks of engine
 * work per block for CHIP CHORD, 4,435 for Wavefolder. Keep a margin for
 * the mixer and dispatch. Spend partial room only on warm reuse of voice
 * zero's own memory. A cold start or a new loan has no such estimate. */
static uint8_t br_chord_settled;

static uint32_t br_chord_fresh_stamp(uint32_t word)
{
    uint32_t stamp = word >> 16;
    uint32_t gap = (stamp - br_chord_room_stamp) & 0x7fffu;
    return (stamp & br_chord_room_stamp & 0x8000u) && gap >= 3u && gap <= 9u &&
           !br_chord_shed_wait && (uint8_t)(word >> 8) == br_chord_overruns_seen;
}

BR_POLY_COLD static uint32_t br_chord_warm_spare(uint32_t p, uint32_t word)
{
    const br_chord_voice_t *c = &br_chord_voice[0];
    uint32_t model = c->model;
    if (!(word & (model == 7u ? BR_CHORD_SPARE_CHIP : model == 9u ? BR_CHORD_SPARE_FOLDER : 0u)) ||
        br_chord_settled < 3u ||
        !br_chord_fresh_stamp(word) || br_kit_start_open ||
        (int32_t)(br_start_next_free - br_start_half) > 0 ||
        c->header != br_chord_header0 || c->arena != br_chord_arena0 ||
        c->env.stage != BR_ENV_OFF || c->shed || plaits_quiet_long(c->header) ||
        plaits_active_engine(c->header) != model) return 0u;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (br_audio_source_worker_fault) return 0u;
#endif
    /* Require a sounding base voice, with no competing starts, engine
     * changes or mixed synth work. A played punch needs no separate rule. */
    if (p >= BR_SYNTH_PARTS || br_mode[p] != 3u || br_env[p].stage == BR_ENV_OFF ||
        br_env[p].stage == BR_ENV_RELEASE || plaits_active_engine(br_dsp[p].plaits) != model)
        return 0u;
    for (uint32_t i = 0u; i < BR_SYNTH_PARTS; ++i) {
        if (br_model_note[i] || br_deferred_start[i].valid) return 0u;
        if (i == p || !br_quiet_part[i]) {
            uint32_t m = br_cached_sound[i].preset - BR_FIRST_PLAITS;
            if (m != model || br_chord_model_ok(i, m) != 1u ||
                br_effective_sound[i].preset != br_cached_sound[i].preset) return 0u;
        }
    }
    for (uint32_t v = 1u; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *o = &br_chord_voice[v];
        if (o->part != 255u && (o->model != model || o->pending || o->fresh || o->shed)) return 0u;
    }
    return 1u;
}
#endif

/* Before the block's jobs (CPU0): stop every voice whose lender no longer lends or was rebuilt, and give back
 * delay lines: a playing delay's as soon as its voice is idle; an unused one when its send goes up or when the
 * sequencer stops; one to punch echo when it has no other (br_chord_echo_give). A voice whose
 * start block has come leaves the tail it was still playing; idle voices count the block's n frames of
 * silence (plaits_skip_frames, as a silent track does), so they turn cold by the same rule as the tracks. */
BR_POLY_COLD static void br_chord_voice_audit(uint32_t n)
{
    uint32_t word = br_chord_voice_room, room = word & BR_CHORD_WHOLE_MASK, stamp = word >> 16;
    uint32_t admitted = 0u;  /* 0 none, 1 on time, 2 late */
    uint32_t reading = !stamp || stamp != br_chord_room_stamp;   /* a new load reading since the last block */
#if BR_CHORD_WARM_SPARE
    /* Recheck at dispatch. A stolen request with another model cannot
     * turn the private hint into a full admission. */
    const br_chord_voice_t *first = &br_chord_voice[0];
    if (!room && first->pending && first->fresh && first->start == first->model &&
        br_chord_warm_spare(first->part, word)) room = 1u;
    if (!br_chord_fresh_stamp(word) || !(word & 255u)) br_chord_settled = 0u;
    else if (br_chord_settled < 3u) ++br_chord_settled;
#endif
    br_chord_room_stamp = (uint16_t)stamp;
    if (br_chord_shed_wait) {
        /* An overrun counted in the wait is the overload the last voice went for: the block it faded in
         * still rendered it, and a reading comes a block or more late. Only one counted after the wait
         * lets another go. */
        --br_chord_shed_wait;
        br_chord_overruns_seen = (uint8_t)(word >> 8);
    } else if ((uint8_t)(word >> 8) != br_chord_overruns_seen) {
        /* The way out: a block ran over. One voice goes (see the comment at BR_CHORD_VOICES). */
        br_chord_overruns_seen = (uint8_t)(word >> 8);
        if (br_chord_shed_one(0u, n)) {
            br_chord_shed_wait = BR_CHORD_SHED_WAIT;
            ++br_chord_kills;
        }
    }
    if (br_chord_echo_want) br_chord_echo_give(n);
    memset(br_chord_work, 0, sizeof br_chord_work);
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        /* A note asked in this block: the engine it will start on is fixed now, however many blocks it waits. */
        if (c->part != 255u && c->pending && c->start == 255u) c->start = (uint8_t)br_chord_start_model(c);
        /* A started fresh voice is in the reading once a new one has come, BR_CHORD_FRESH_SEEN blocks on. */
        if (c->fresh == 255u && (c->part == 255u || (reading && br_start_half - c->due >= BR_CHORD_FRESH_SEEN)))
            c->fresh = 0u;
        if (c->part != 255u && c->pending && (int32_t)(br_start_half - c->due) >= 0) {
            if (c->fresh) {
                /* Late starts can pile up while room is low. Give each a
                 * separate block again. On-time warm notes on different
                 * tracks can still start together. */
                uint32_t late = c->due != br_start_half;
                if (admitted && (late || admitted == 2u)) goto lender;
                /* Room now, not when it was asked for. */
                if ((br_chord_shed_wait || room <= br_chord_fresh_unseen(0u)) &&
                    !(c->lend_delay != 255u && c->delay_in_use)) {
                    if (c->fresh > BR_CHORD_FRESH_WAIT) br_chord_voice_refuse(c);
                    else ++c->fresh;
                    goto lender;
                }
                admitted = 1u + late; c->fresh = 255u; c->due = br_start_half;
            }
            c->go = 1u; c->tail_part = 255u;
        }
lender:
        if (c->lend_delay != 255u) {
            uint32_t q = c->lend_delay;
            if (c->part == 255u && (c->delay_in_use || br_chord_delay_send_requested(q) || !br_playing))
                br_chord_delay_back(c);
            else if (c->part != 255u && !c->delay_in_use && br_chord_delay_send_requested(q))
                c->delay_in_use = 1u;             /* its send went up under a sounding voice: the delay waits */
            else if (c->part == 255u && c->model != 255u) plaits_skip_frames(c->header, n);
        } else {
            uint32_t lost = (c->lend_header != 255u && (!br_chord_lender(c->lend_header) ||
                                                         br_dsp_generation[c->lend_header] != c->gen_header)) ||
                (c->lend_arena != 255u && (!br_chord_lender(c->lend_arena) ||
                                            br_dsp_generation[c->lend_arena] != c->gen_arena));
            /* An idle voice is checked too: its lender is about to use the memory its state was built in
             * (an engine change inside Plaits keeps br_dsp_generation), so it must not restart from it. */
            if (c->part == 255u) {
                if (lost) br_chord_forget(c);
                else if (c->model != 255u) plaits_skip_frames(c->header, n);
                continue;
            }
            if (lost) br_chord_kill(c);
        }
        /* A waiting note still renders its predecessor's release on the
         * old track. The new engine first contributes on its start block. */
        uint32_t p = c->pending && !c->go ? c->tail_part : c->part;
        if (p < BR_SYNTH_PARTS) {
            uint32_t model = c->go ? c->start : c->model;
            br_chord_work[p] = (br_chord_work[p] + 1u) | (8u << (model & 31u));
        }
    }
}

/* One more note of part p on a chord voice: root is the note that ends it (br_chord_voice_release), rank its
 * priority (lower is kept longer), k its place in a chord (it starts k + 1 blocks after the step note when cold).
 * 1: a voice was given; 0: refused (no room and nothing of lower priority to take). */
BR_POLY_COLD static uint32_t br_chord_voice_ask(uint32_t p, uint32_t root, uint32_t note, uint32_t rank, uint32_t k, uint32_t velocity)
{
    uint32_t v, pick = BR_CHORD_VOICES, pick_rank = rank, fresh = 0u, unheard = 0u;
    /* A 16 KB engine plays only on a voice with that much working space: a delay voice with a header piece,
     * or one it takes from another 16 KB note. */
    uint32_t big = br_is_plaits(br_cached_sound[p].preset) &&
        br_chord_model_ok(p, br_cached_sound[p].preset - BR_FIRST_PLAITS) == 2u;
    /* Within the load room: a voice whose memory changes no sound, else a playing delay (T3, T2, T1).
     * Then a releasing voice; then the lowest-priority sounding voice below this note's priority. */
    uint32_t wait = 0u;
    uint32_t word = br_chord_voice_room;
#if BR_CHORD_WARM_SPARE
    if ((word & (BR_CHORD_SPARE_CHIP | BR_CHORD_SPARE_FOLDER)) &&
        br_chord_voice[0].part == 255u && br_chord_warm_spare(p, word) && br_chord_bind(0u)) {
        pick = 0u; fresh = 1u;
    } else
#endif
    if ((word & BR_CHORD_WHOLE_MASK) > br_chord_fresh_unseen(1u) && !br_chord_shed_wait) {
        for (v = 0u; v < BR_CHORD_VOICES && pick == BR_CHORD_VOICES; ++v)
            if (br_chord_voice[v].part == 255u &&
                (v < BR_CHORD_DELAY_VOICE ? !big && br_chord_bind(v) : br_chord_bind_delay(v, 0u, big, &wait))) { pick = v; fresh = 1u; }
        for (uint32_t q = BR_SYNTH_PARTS; q-- > 0u && pick == BR_CHORD_VOICES; ) {
            v = BR_CHORD_DELAY_VOICE + q;
            if (br_chord_voice[v].part == 255u && br_chord_bind_delay(v, 1u, big, &wait)) { pick = v; fresh = 1u; }
        }
    }
    /* Then a voice nobody hears any more: its envelope has ended and it only waits out its engine's quiet
     * time before it is idle (3 s for SPEECH, NOISE and PARTICLES; br_chord_voice_mix). It renders already, so
     * it brings no new load and needs no room, and taking it takes no sound. */
    if (pick == BR_CHORD_VOICES)
        for (v = 0u; v < BR_CHORD_VOICES; ++v) {
            const br_chord_voice_t *c = &br_chord_voice[v];
            if (c->part == 255u || c->shed || (big && !c->head)) continue;
            if (!c->pending && c->env.stage == BR_ENV_OFF) { pick = v; unheard = 1u; break; }
            /* The first release beats any 8-bit rank. Keep looking for an unheard voice. */
            uint32_t score = !c->pending && c->env.stage == BR_ENV_RELEASE ? 256u : c->rank;
            if (score > pick_rank) { pick = v; pick_rank = score; }
        }
    if (pick == BR_CHORD_VOICES) { ++br_chord_refusals; return 0u; }
    br_chord_voice_t *c = &br_chord_voice[pick];
    uint32_t waiting = !fresh && c->pending && c->fresh;   /* taken while it waited on room: it waits on */
    if (fresh) c->tail_part = 255u;
    else {
        if (!unheard) ++br_chord_steals;
        if (!c->pending) {                /* sounding: it releases and plays on as a tail until the new start */
            br_chord_voice_off(c);
            c->tail_part = c->env.stage != BR_ENV_OFF ? c->part : 255u; c->tail_note = c->note;
        } else if (c->root & 0x80u) br_chord_request_refuse(c);  /* a played note also needs the fallback */
    }
    c->part = (uint8_t)p; c->root = (uint8_t)root; c->note = (uint8_t)note; c->rank = (uint8_t)rank;
    c->start = 255u;
    c->velocity = (uint8_t)br_bound(velocity, 127u);
    c->channel = br_live_channel;
    c->late_off = 0u; c->asked = br_start_half;
    {   /* Cold by the tracks' rule (br_start_note): not built yet, or silent for plaits_quiet_long. A cold
         * start takes a block of its own. Even a warm voice waits k + 1 blocks
         * (more for a new delay line). */
        uint32_t cold = c->model == 255u || (c->env.stage == BR_ENV_OFF && plaits_quiet_long(c->header));
        uint32_t at = br_start_half + (fresh ? wait : 0u) + 1u + k;
        if (cold) {
            if ((int32_t)(br_start_next_free - at) > 0) at = br_start_next_free;
            br_start_next_free = at + 1u;
        }
        c->due = at; c->pending = 1u; c->go = 0u; c->fresh = (uint8_t)(fresh || waiting); c->shed = 0u;
    }
    return 1u;
}

/* A chord step started on part p (after br_start_note for its step note): request its other notes. */
static void br_chord_voice_step(uint32_t p, uint32_t word, uint32_t velocity)
{
    uint32_t k, root = BR_STEP_NOTE(word);
    if (p >= BR_SYNTH_PARTS) return;
    /* The track's next step: notes of an ended step that are still waiting for their start are given up. */
    for (k = 0u; k < BR_CHORD_VOICES; ++k)
        if (br_chord_voice[k].part == p && br_chord_voice[k].pending && br_chord_voice[k].late_off)
            br_chord_voice_unask(&br_chord_voice[k]);
    if (br_mode[p] != 3u || !br_is_plaits(br_cached_sound[p].preset) ||
        !(word & BR_STEP_CHORD_MASK)) return;
    for (k = 0u; k < BR_STEP_CHORD_EXTRA; ++k) {
        uint32_t offset = BR_STEP_CHORD_OFFSET(word, k), note = root + offset, rank = k * BR_SYNTH_PARTS + p;
        if (!offset) break;
        if (note > 127u || !br_chord_model_ok(p, br_cached_sound[p].preset - BR_FIRST_PLAITS)) { ++br_chord_refusals; continue; }
        (void)br_chord_voice_ask(p, root, note, rank, k, velocity);
    }
}

/* A POLY track can use a chord voice for each new pitch when a held note
 * or the sequencer already occupies the track's own voice. */
static uint32_t br_chord_live_ok(uint32_t p)
{
    uint32_t mode;
    if (p >= BR_SYNTH_PARTS || br_mode[p] != 3u || !br_is_plaits(br_cached_sound[p].preset) ||
        !br_chord_model_ok(p, br_cached_sound[p].preset - BR_FIRST_PLAITS)) return 0u;
    mode = br_part[p].sound.voice_mode;
#if defined(BR_SPLIT_AUDIO)
    if (mode == 1u || (mode == 0u && br_poly_user_off)) return 0u;   /* MONO */
#else
    if (mode == 1u) return 0u;
#endif
    return 1u;
}
static uint32_t br_chord_live_held(uint32_t p, uint32_t note)
{
#if BR_POLY_SIZE_CONSTRAINED && defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        const br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part == p && c->root == (0x80u | note) && !c->late_off && !c->shed &&
            (c->pending || (c->env.stage != BR_ENV_OFF && c->env.stage != BR_ENV_RELEASE))) return 1u;
    }
    return 0u;
}
static uint32_t br_chord_live_on(uint32_t p, uint32_t note, uint32_t velocity)
{
    if (!br_chord_live_ok(p)) return 0u;
    /* Rank as a step chord's first note. Its ending note has bit 7 set: only its own note-off ends it, never
     * the end of a step of the same pitch. The notes of a chord played at once start a block apart, as a
     * step chord's do. */
    if (br_chord_live_half != br_start_half) {
        br_chord_live_half = br_start_half; memset(br_chord_live_k, 0, sizeof br_chord_live_k);
    }
    if (!br_chord_voice_ask(p, 0x80u | note, note, p, br_chord_live_k[p], velocity)) return 0u;
    if (br_chord_live_k[p] < 255u) ++br_chord_live_k[p];
    return 1u;
}

/* The step note of part p (0..127), a played note (bit 7 set, br_chord_live_on) or every note (256 and up) ends. A voice still waiting for its start keeps its
 * note and ends as long after its start as the step note lasted (at least a block); when the track stops
 * (256) it is given up, as it is when the track's next step starts first (br_chord_voice_step). */
BR_POLY_COLD static void br_chord_voice_release(uint32_t p, uint32_t note)
{
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part != p || (note < 256u && note != c->root)) continue;
        if (c->pending) {
            if (note >= 256u) br_chord_voice_unask(c);
            else if (!c->late_off) {
                c->late_off = 1u; c->hold = br_start_half - c->asked;
                if (!c->hold) c->hold = 1u;
            }
            continue;
        }
        c->late_off = 0u;
        br_chord_voice_off(c);
    }
}

/* MPE (midi_mpe.h): a voice of zone track p whose note came on `channel` takes that channel's bend, and its
 * slide and pressure move TIMBRE and COLOR around the knobs' values. Returns the pitch; *timbre and *color
 * are 0..127. channel 0, or a track that is not the zone: the track's own values. */
BR_POLY_COLD static int32_t br_mpe_voice(uint32_t p, uint32_t channel, int32_t pitch, uint32_t *timbre, uint32_t *color)
{
    if (channel && channel < BR_MPE_CHANNELS && br_mpe_part == p + 1u) {
        pitch += br_mpe_bend_q7[channel];
        *timbre = br_mpe_timbre(*timbre, br_mpe_slide[channel]);
        *color = br_mpe_color(*color, br_mpe_pressure[channel]);
    }
    return pitch < 0 ? 0 : pitch > 16383 ? 16383 : pitch;
}
/* A chord has two distinct rounding steps. Keep the envelope multiply
 * before the signed gain division. PI32 LLVM lowers /16129 to a signed
 * high multiply and shifts without the unsigned remainder correction. */
static inline int32_t br_chord_sample(int32_t raw, uint32_t amp, uint32_t gain)
{
    int32_t sample = (raw * (int32_t)amp) >> 15;
    return (int32_t)((uint32_t)sample * gain) / 16129;
}

static __attribute__((noinline)) void br_chord_mix_samples(
    br_chord_voice_t *c, const br_sound_t *s, uint32_t calibration,
    const int16_t *samples, int32_t *row, uint32_t n)
{
    br_env_t *e = &c->env;
    uint32_t level = s->mute ? 0u : br_bound(s->level, 127u);
    uint32_t steady = br_env_level_gain(e->velocity, level, calibration);
    /* Inside one uninterrupted segment only position changes per sample.
     * Leave stage boundaries, gates, velocity ramps and LPG to the scalar loop. */
    if (n && !s->amp_mode && !e->velocity_gain_ramp_left && !e->lpg_gate_remaining) {
        uint32_t pos = e->pos, step = br_env_fall_step(e, n);
        if (step) {
            for (uint32_t i = 0; i < n; ++i) {
                pos -= step;
                row[i] += br_chord_sample(samples[i], br_env_level(pos), steady);
            }
            e->pos = pos;
            e->amp = br_env_level(pos);
            return;
        }
        if (e->stage == BR_ENV_ATTACK &&
            pos + (uint64_t)e->attack_step * n < (32767u << 16)) {
            for (uint32_t i = 0; i < n; ++i) {
                pos += e->attack_step;
                row[i] += br_chord_sample(samples[i], pos >> 16, steady);
            }
            e->pos = pos;
            e->amp = pos >> 16;
            return;
        }
        if (e->stage == BR_ENV_SUSTAIN) {
            for (uint32_t i = 0; i < n; ++i)
                row[i] += br_chord_sample(samples[i], e->amp, steady);
            return;
        }
    }
    uint32_t full = br_env_level_gain(127u, level, calibration);
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t gain = steady;
        if (e->velocity_gain_ramp_left)
            gain = (br_env_advance_velocity_gain(e) * full + 16384u) >> 15;
        br_env_advance(e);
        int32_t raw = s->amp_mode ? br_lpg_sample(samples[i], e->amp, &c->lpg) : samples[i];
        row[i] += br_chord_sample(raw, e->amp, gain);
    }
}

/* Part p's job, after the track's own envelope stage: start due notes, render, add to the row. */
BR_POLY_COLD static void br_chord_voice_mix(uint32_t p, int32_t *row, uint32_t n)
{
    const br_sound_t *s = &br_effective_sound[p];
    uint32_t track_model = s->preset - BR_FIRST_PLAITS;
    uint32_t plays = br_mode[p] == 3u && br_is_plaits(s->preset);   /* 0: no chord voice plays on this track now */
    int16_t samples[BR_BLOCK];
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        int32_t pitch;
        /* A voice waiting for its start plays nothing on its new track; one taken while it sounded is still
         * the releasing tail of its old note on its old track (tail_part). */
        uint32_t tail = c->pending && !c->go, note;
        if (tail ? c->tail_part != p : c->part != p) continue;
        /* The track is no synth engine any more. A sounding voice keeps the engine it started on, which its
         * working space holds, whatever the track's own voice plays now. */
        if (n > BR_BLOCK || !c->header || !plays) {
            if (tail) c->tail_part = 255u; else br_chord_kill(c);
            continue;
        }
        if (tail && c->env.stage == BR_ENV_OFF) { c->tail_part = 255u; continue; }
        note = tail ? c->tail_note : c->note;
        if (!tail && c->pending) {                /* its start block */
            /* A note starts on the engine fixed when it was asked (br_chord_start_model) and keeps it until
             * the voice's next note. One its working space does not hold is not played (the track's sound
             * was replaced by a large engine between the ask and this block). */
            uint32_t model = c->start != 255u ? c->start : track_model;
            c->pending = c->go = 0u;
            if (model >= BR_PLAITS_MODEL_COUNT || br_chord_model_size(model) > 1u + (c->head != 0u)) {
                br_chord_kill(c); ++br_chord_refusals; continue;
            }
            if (c->model == 255u) {
                if (!plaits_split_state_init(c->header, sizeof br_chord_header0, c->arena,
                                             c->head ? 2u * BR_CHORD_ARENA_BYTES : BR_CHORD_ARENA_BYTES,
                                             model, 0x43484f52u + v)) { br_chord_kill(c); ++br_chord_refusals; continue; }
                c->env.stage = BR_ENV_OFF;
            }
            c->model = (uint8_t)model;
            {
                uint32_t timbre = br_bound(s->timbre, 127u), color = br_bound(s->color, 127u);
                pitch = br_mpe_voice(p, c->channel, (int32_t)br_map_pitch_q7(p, c->note), &timbre, &color);
            if (c->env.stage == BR_ENV_OFF) c->lpg = 0;
            br_env_start_state(&c->env, c->note, c->velocity, s, 1u);
            c->gate = (uint8_t)BR_PLAITS_GATE_FOLLOWS_ENV(model);
            plaits_note_on(c->header, model, pitch,
                (uint16_t)br_scale_7bit_q15_exact(timbre),
                (uint16_t)br_scale_7bit_q15_exact(color),
                (uint16_t)br_scale_7bit_q15_exact(br_bound(s->plaits_harmonics, 127u)), c->velocity);
            }
            ++br_chord_starts;
        }
        if (!tail && c->late_off) {               /* its step's note ended before it started */
            if (c->hold) --c->hold; else { c->late_off = 0u; br_chord_voice_off(c); }
        }
        if (c->env.stage == BR_ENV_OFF) {
            if (c->gate) { plaits_note_off(c->header, 128u); c->gate = 0u; }
            if (plaits_quiet(c->header)) { c->part = 255u; c->late_off = 0u; c->shed = 0u; continue; }
        }
        {   /* a tail plays its old note without the new note's channel */
            uint32_t timbre = s->timbre, color = s->color;
            uint32_t channel = !tail && br_mpe_part == p + 1u ? c->channel : 0u;
            if (channel) { timbre = br_bound(timbre, 127u); color = br_bound(color, 127u); }
            pitch = br_mpe_voice(p, channel, (int32_t)br_map_pitch_q7(p, note), &timbre, &color);
        plaits_render(c->header, c->model, pitch,
            br_fine_q15(p, BR_FINE_TIMBRE, timbre),
            br_fine_q15(p, BR_FINE_COLOR, color),
            br_fine_q15(p, BR_FINE_HARMONICS, s->plaits_harmonics),
            (uint16_t)br_scale_7bit_q15_exact(br_bound(s->plaits_aux, 127u)), samples, n);
        }
        if (c->env.stage == BR_ENV_OFF) continue;
        br_env_refresh(&c->env, s, 1u);
        {   /* envelope, LPG and gain arithmetic as the track's own voice */
            uint32_t calibration = br_audio_preset_gain(BR_FIRST_PLAITS + c->model);   /* its own engine's */
            br_chord_mix_samples(c, s, calibration, samples, row, n);
            if (c->shed && !c->env.velocity_gain_ramp_left) br_chord_voice_rest(c);   /* faded out (br_chord_voice_audit) */
        }
    }
}

/* Whole-unit polyphony is about to take the DSP slots and delay lines: stop every voice, return every line. */
BR_COLD_SIZE static void br_chord_voice_drop_all(void)
{
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        br_chord_voice_t *c = &br_chord_voice[v];
        if (c->part != 255u) br_chord_kill(c);
        if (c->lend_delay != 255u) br_chord_delay_back(c);
    }
}

static uint32_t br_chord_voice_sounding(void)
{
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) if (br_chord_voice[v].part != 255u) return 1u;
    return 0u;
}

/* Read-only state for diagnostic 0xBE (instrument_diagnostic.c): words 0-6 schema (1), voices, load room
 * (the whole word, instrument.h), starts, refusals (with fresh voices given up), steals, kills (with voices
 * let go after an overrun); 7 the delay lines lent (bit per track); 8-9 each voice's part (byte v,
 * 255 idle); 10-11 each voice's note; 12 the lending tracks now (bit per synth track). */
BR_COLD_SIZE BR_AUDIO_API void br_chord_voice_snapshot(uint32_t words[BR_CHORD_DIAG_WORDS])
{
    uint32_t v, lenders = 0u;
    for (v = 0u; v < BR_CHORD_DIAG_WORDS; ++v) words[v] = 0u;
    words[0] = 1u; words[1] = BR_CHORD_VOICES; words[2] = br_chord_voice_room;
#if BR_CHORD_WARM_SPARE
    words[2] &= ~(BR_CHORD_SPARE_CHIP | BR_CHORD_SPARE_FOLDER);
#endif
    words[3] = br_chord_starts; words[4] = br_chord_refusals; words[5] = br_chord_steals; words[6] = br_chord_kills;
    for (v = 0u; v < BR_CHORD_VOICES; ++v) {
        if (br_chord_voice[v].lend_delay != 255u) words[7] |= 1u << br_chord_voice[v].lend_delay;
        words[8u + v / 4u] |= (uint32_t)br_chord_voice[v].part << (8u * (v & 3u));
        words[10u + v / 4u] |= (uint32_t)br_chord_voice[v].note << (8u * (v & 3u));
    }
    for (v = 0u; v < BR_SYNTH_PARTS; ++v) if (br_chord_lender(v)) lenders |= 1u << v;
    words[12] = lenders;
}

BR_COLD_SIZE static void br_chord_voice_init(void)
{
    for (uint32_t v = 0u; v < BR_CHORD_VOICES; ++v) {
        memset(&br_chord_voice[v], 0, sizeof br_chord_voice[v]);
        br_chord_voice[v].part = br_chord_voice[v].model = 255u;
        br_chord_voice[v].lend_header = br_chord_voice[v].lend_arena = br_chord_voice[v].lend_delay = 255u;
        br_chord_voice[v].tail_part = 255u;
    }
    br_chord_live_half = 0u; memset(br_chord_live_k, 0, sizeof br_chord_live_k);
    br_chord_shed_wait = 0u; br_chord_room_stamp = 0u;
#if BR_CHORD_WARM_SPARE
    br_chord_settled = 0u;
#endif
    br_chord_overruns_seen = (uint8_t)(br_chord_voice_room >> 8);   /* overruns before now are not this engine's */
}
#endif

static __attribute__((noinline)) void br_source_clear(int32_t *row, uint32_t n)
{
#if defined(__clang__)
#pragma clang loop unroll_count(8)
#endif
    for (uint32_t i = 0; i < n; ++i) row[i] = 0;
}

/* Source work is isolated from track AMP, filter, Gate and quiet processing.
 * Events and controls are prepared on CPU0 before any source jobs run. */
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
/* Keep the synth PCM scratch off each kit worker's stack. */
static __attribute__((noinline)) void br_engine_synth_source(
    uint32_t p, int32_t *output, uint32_t n, uint32_t slot)
{
    int16_t samples[BR_BLOCK];
    br_sound_t *s = &br_effective_sound[p];
    br_env_t *e = &br_env[p];
    (void)slot;
    int32_t mapped = (int32_t)br_map_pitch_q7(p, e->note);
    int32_t pitch = mapped;
    if (p < BR_SYNTH_PARTS && br_mono_glide[p].valid) {
        int32_t target = br_mono_glide[p].target_q16 >> 16;
        pitch = (int32_t)br_glide_advance(&br_mono_glide[p], n) + mapped - target;
    }
    uint32_t timbre = s->timbre, color = s->color;
    if (p < BR_SYNTH_PARTS && br_mpe_track_channel[p] && br_mpe_part == p + 1u) {
        timbre = br_bound(timbre, 127u); color = br_bound(color, 127u);
        pitch = br_mpe_voice(p, br_mpe_track_channel[p], pitch, &timbre, &color);
    }
    if (pitch < 0) pitch = 0; else if (pitch > 16383) pitch = 16383;
    if (br_plaits_gate_hold[p] && e->stage == BR_ENV_OFF) {
        br_plaits_gate_hold[p] = 0u;            /* the amp release has ended: now the engine's own */
        plaits_note_off(br_dsp[p].plaits, 128u);
    }
    if (e->stage != BR_ENV_OFF || !plaits_quiet(br_dsp[p].plaits)) {
#if defined(FM1_DEVICE)
        uint32_t synth_start = fm1_ticks();
#endif
        plaits_render(br_dsp[p].plaits, s->preset - BR_FIRST_PLAITS, pitch,
            br_fine_q15(p, BR_FINE_TIMBRE, timbre),
            br_fine_q15(p, BR_FINE_COLOR, color),
            br_fine_q15(p, BR_FINE_HARMONICS, s->plaits_harmonics),
            (uint16_t)(br_scale_7bit_q15_exact(br_bound(s->plaits_aux, 127u))),
            samples, n);
#if defined(FM1_DEVICE)
        br_diagnostic_part_synth_ticks[p][slot] += fm1_ticks() - synth_start;
#endif
        if (e->stage != BR_ENV_OFF) {
#if defined(__clang__)
#pragma clang loop unroll_count(8)
#endif
            for (uint32_t i = 0; i < n; ++i) output[i] = samples[i];
            return;
        }
    } else plaits_skip_frames(br_dsp[p].plaits, n);
    /* An off envelope can still advance a tail, but its row stays silent. */
    br_source_clear(output, n);
}
#endif

static void br_engine_source_part(uint32_t p, int32_t *output,
                                  int32_t *key, uint32_t n, uint32_t lane_mask)
{
    uint32_t slot = br_audio_kit_job_slot(lane_mask);
    (void)slot;
#if !BR_KIT_KEY_ROWS
    /* job->key names a row for the finalizer. Never pass it to the kit as
     * a second accumulator, which would add every sample twice. */
    key = 0;
#endif
    if (br_mode[p] != 4u) {
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        br_engine_synth_source(p, output, n, slot);
#else
        br_source_clear(output, n);
#endif
        return;
    }
#if defined(FM1_DEVICE)
    uint32_t synth_start = fm1_ticks();
#endif
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    void *state = br_plaits_kit_job_state(p, lane_mask);
    if (BR_IDLE_SKIP_KIT_LANES && plaits_kit_quiet_mask(state, lane_mask)) {
        br_source_clear(output, n);
        if (key) br_source_clear(key, n);
    } else if (n) {
        const br_kit_source_controls_t *controls = &br_audio_kit_source_controls[p];
        /* The kit API splits at 32 frames and consumes pending hits even on
         * an empty request. Leave them pending until there is work to do. */
        plaits_kit_render_keyed_mask(state, &br_effective_sound[p], controls->level,
            controls->gate_frames, lane_mask, output, key, n);
    }
#endif
#if defined(FM1_DEVICE)
    br_diagnostic_part_synth_ticks[p][slot] += fm1_ticks() - synth_start;
#endif
}

#ifdef BR_SPLIT_AUDIO
BR_POLY_COLD static int32_t br_engine_post_part_row(uint32_t p, int32_t *row,
                                       int32_t *key, uint32_t n);

#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
static void br_audio_failure_profile_stage_begin(br_audio_source_job_t *job,
                                                 uint32_t stage,
                                                 uint32_t started)
{
    job->failure_profile_stage_start_tick = started;
    job->failure_profile_stage_flags &= ~BR_AUDIO_FAILURE_STAGE_ACTIVE_MASK;
    job->failure_profile_stage_flags |= BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID |
        ((stage << BR_AUDIO_FAILURE_STAGE_ACTIVE_SHIFT) &
         BR_AUDIO_FAILURE_STAGE_ACTIVE_MASK);
}

static void br_audio_failure_profile_stage_end(br_audio_source_job_t *job,
                                               uint32_t stage,
                                               uint32_t done_flag,
                                               uint32_t ended)
{
    uint32_t active = (job->failure_profile_stage_flags &
                       BR_AUDIO_FAILURE_STAGE_ACTIVE_MASK) >>
                      BR_AUDIO_FAILURE_STAGE_ACTIVE_SHIFT;
    if (!(job->failure_profile_stage_flags &
          BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) || active != stage) return;
    switch (stage) {
    case BR_AUDIO_FAILURE_STAGE_ID_SOURCE:
        job->failure_profile_source_ticks =
            ended - job->failure_profile_stage_start_tick;
        break;
    case BR_AUDIO_FAILURE_STAGE_ID_MERGE:
        job->failure_profile_merge_ticks =
            ended - job->failure_profile_stage_start_tick;
        break;
    case BR_AUDIO_FAILURE_STAGE_ID_POST:
        job->failure_profile_post_ticks =
            ended - job->failure_profile_stage_start_tick;
        break;
    case BR_AUDIO_FAILURE_STAGE_ID_FX:
        job->failure_profile_fx_ticks =
            ended - job->failure_profile_stage_start_tick;
        break;
    default:
        return;
    }
    job->failure_profile_stage_flags |= done_flag;
    job->failure_profile_stage_flags &=
        ~(BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID |
          BR_AUDIO_FAILURE_STAGE_ACTIVE_MASK);
}
#endif

uint32_t br_audio_worker_sources(void *opaque_job)
{
    br_audio_source_job_t *job = (br_audio_source_job_t *)opaque_job;
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER
    uint32_t timing_core = 0u, timing_started = 0u;
#endif
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    uint32_t timing_finished = 0u;
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
    uint32_t stage_started = 0u;
#endif
    if (!job || !job->output || job->part >= BR_PARTS || job->frames > BR_BLOCK) return 0u;
    const uint32_t tj = BR_IDLE_JOB(job);
    (void)tj;
    BR_TRACE_STAMP(BR_TS_JSTART + tj);
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
    job->failure_profile_start_tick = 0u;
    job->failure_profile_flags = 0u;
#endif
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    job->failure_profile_stage_flags = 0u;
    job->failure_profile_stage_start_tick = 0u;
    job->failure_profile_source_ticks = 0u;
    job->failure_profile_merge_ticks = 0u;
    job->failure_profile_post_ticks = 0u;
    job->failure_profile_fx_ticks = 0u;
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER
    if (br_audio_source_fx_fusion_active
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
        && br_audio_job_timing_collect
#endif
        ) {
        timing_core = br_audio_job_timing_core();
        timing_started = br_audio_job_timing_now();
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
        job->failure_profile_start_tick = timing_started;
        job->failure_profile_flags |= BR_AUDIO_FAILURE_JOB_START_VALID;
        job->executor_core = timing_core;
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        stage_started = timing_started;
#endif
    }
#endif
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    if (job->failure_profile_flags & BR_AUDIO_FAILURE_JOB_START_VALID)
        br_audio_failure_profile_stage_begin(
            job,
            job->kind == BR_AUDIO_JOB_KIT_FINALIZE ?
                BR_AUDIO_FAILURE_STAGE_ID_MERGE :
                BR_AUDIO_FAILURE_STAGE_ID_SOURCE,
            timing_started);
#endif
    if (job->kind == BR_AUDIO_JOB_TRACK_FX ||
        job->kind == BR_AUDIO_JOB_SHARED_REVERB) {
        /* Effects: the track's source job has completed, its row is final.
         * Shared reverb: reads only the previous block's sends. */
        if (job->kind == BR_AUDIO_JOB_TRACK_FX)
            br_audio_call_fx_fusion_process_track(job->part, job->output,
                                                  job->frames);
        else {
            br_audio_call_fx_shared_reverb(job->frames);
#if defined(BR_FX_GLOBAL_DELAY) && BR_FX_GLOBAL_DELAY
            br_audio_call_fx_shared_delay(job->frames);
#endif
        }
        BR_TRACE_STAMP(BR_TS_JEND + tj);
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        /* 0x91 FX counts include split track effects and shared reverb;
         * the latter is attributed to its graph host part. */
        br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 1u);
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
        br_audio_job_timing_job_end(job, timing_core, timing_started);
#elif BR_AUDIO_FUSION_EWMA_SCHEDULER
        if (br_audio_source_fx_fusion_active) {
            job->duration_ticks = br_audio_job_timing_now() - timing_started;
            job->executor_core = timing_core;
        }
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
        job->failure_profile_flags |= BR_AUDIO_FAILURE_JOB_CALLBACK_RETURNED;
#endif
        return 1u;
    }
    if (job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
        job->kind == BR_AUDIO_JOB_TRACK_SOURCE) {
        br_engine_source_part(job->part, job->output, job->key, job->frames,
                              job->lane_mask ? job->lane_mask : BR_DRUM_ALL_MASK);
        BR_TRACE_STAMP(BR_TS_JSRC + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_SOURCE,
                BR_AUDIO_FAILURE_STAGE_SOURCE_DONE, timing_finished);
            br_audio_failure_profile_stage_begin(
                job, BR_AUDIO_FAILURE_STAGE_ID_POST, timing_finished);
        }
#endif
        br_audio_fused_osc_block[job->part] = br_engine_post_part_row(
            job->part, job->output, br_comp_key_row(job->part), job->frames);
        BR_TRACE_STAMP(BR_TS_JPOST + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_POST,
                BR_AUDIO_FAILURE_STAGE_POST_DONE, timing_finished);
            br_audio_failure_profile_stage_begin(
                job, BR_AUDIO_FAILURE_STAGE_ID_FX, timing_finished);
        }
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 0u);
        stage_started = br_audio_job_timing_collect ?
            br_audio_job_timing_now() : 0u;
#endif
        if (job->kind == BR_AUDIO_JOB_FUSED_TRACK)
            br_audio_call_fx_fusion_process_track(job->part, job->output,
                                                  job->frames);
        BR_TRACE_STAMP(BR_TS_JEND + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_FX,
                BR_AUDIO_FAILURE_STAGE_FX_DONE, timing_finished);
        }
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        if (job->kind == BR_AUDIO_JOB_FUSED_TRACK)
            br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 1u);
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        br_audio_job_timing_job_end_at(job, timing_core, timing_started,
                                       timing_finished);
#else
        br_audio_job_timing_job_end(job, timing_core, timing_started);
#endif
#elif BR_AUDIO_FUSION_EWMA_SCHEDULER
        if (br_audio_source_fx_fusion_active) {
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
            job->duration_ticks = timing_finished - timing_started;
#else
            job->duration_ticks = br_audio_job_timing_now() - timing_started;
#endif
            job->executor_core = timing_core;
        }
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
        job->failure_profile_flags |= BR_AUDIO_FAILURE_JOB_CALLBACK_RETURNED;
#endif
        return 1u;
    }
    if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
        uint32_t i, lane;
        const uint32_t frames = job->frames;
        int32_t *const merged = job->output;
        int32_t *const comp_key = br_comp_key_row(job->part);
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        const uint32_t saturate = br_mode[job->part] == 4u;
#endif
#if BR_AUDIO_KIT_FINALIZE_SINGLE_KEY && BR_AUDIO_FUSION_FOUR_WAY_KIT
        if (!br_pipeline_enabled) {
            /* Each lane owns a distinct bit. Only the frozen drum source
             * can match, and out-of-range slots return null. */
            const uint32_t slot = br_source_compressor.source - BR_COMP_DRUM_1;
            const int32_t *single_key = br_audio_kit_key_output(
                job->part, slot, br_audio_kit_key_lane_mask(slot));
            /* A bypassed detector still needs a completely silent row.
             * Choose once so neither case scans four key pointers per frame. */
            if (single_key) {
#if defined(__clang__)
#pragma clang loop unroll_count(8)
#endif
                for (i = 0u; i < frames; ++i) comp_key[i] = single_key[i];
            } else {
                br_source_clear(comp_key, frames);
            }
            for (i = 0u; i < frames; ++i) {
                int32_t sample = 0;
                for (lane = 0u; lane < BR_AUDIO_KIT_JOB_LANES; ++lane)
                    sample += br_audio_kit_partial[0][lane][i];
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
                if (saturate) {
                    if (sample > 32767) sample = 32767;
                    if (sample < -32768) sample = -32768;
                }
#endif
                merged[i] = sample;
            }
        } else
#endif
        {
            const int32_t *key_row[BR_AUDIO_KIT_JOB_LANES];
            for (lane = 0u; lane < BR_AUDIO_KIT_JOB_LANES; ++lane)
                key_row[lane] = br_audio_kit_key_output(
                    job->part, lane, br_audio_kit_key_lane_mask(lane));
            for (i = 0u; i < frames; ++i) {
                int32_t sample = 0, key_sample = 0;
                for (lane = 0u; lane < BR_AUDIO_KIT_JOB_LANES; ++lane) {
                    const int32_t *key = key_row[lane];
                    sample += br_audio_kit_partial[0][lane][i];
                    if (key) key_sample += key[i];
                }
                comp_key[i] = key_sample;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
                if (saturate) {
                    if (sample > 32767) sample = 32767;
                    if (sample < -32768) sample = -32768;
                }
#endif
                merged[i] = sample;
            }
        }
#if defined(BR_AUDIO_TEST_FINALIZER_OBSERVE)
        BR_AUDIO_TEST_FINALIZER_OBSERVE(job->part, job->output, job->frames);
#endif
        BR_TRACE_STAMP(BR_TS_JSRC + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_MERGE,
                BR_AUDIO_FAILURE_STAGE_MERGE_DONE, timing_finished);
            br_audio_failure_profile_stage_begin(
                job, BR_AUDIO_FAILURE_STAGE_ID_POST, timing_finished);
        }
#endif
        br_audio_fused_osc_block[job->part] = br_engine_post_part_row(
            job->part, job->output, br_comp_key_row(job->part), job->frames);
        BR_TRACE_STAMP(BR_TS_JPOST + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_POST,
                BR_AUDIO_FAILURE_STAGE_POST_DONE, timing_finished);
            br_audio_failure_profile_stage_begin(
                job, BR_AUDIO_FAILURE_STAGE_ID_FX, timing_finished);
        }
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 0u);
        stage_started = br_audio_job_timing_collect ?
            br_audio_job_timing_now() : 0u;
#endif
        br_audio_call_fx_fusion_process_track(job->part, job->output,
                                              job->frames);
        BR_TRACE_STAMP(BR_TS_JEND + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        if (job->failure_profile_stage_flags &
            BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
            timing_finished = br_audio_job_timing_now();
            br_audio_failure_profile_stage_end(
                job, BR_AUDIO_FAILURE_STAGE_ID_FX,
                BR_AUDIO_FAILURE_STAGE_FX_DONE, timing_finished);
        }
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
        br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 1u);
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        br_audio_job_timing_job_end_at(job, timing_core, timing_started,
                                       timing_finished);
#else
        br_audio_job_timing_job_end(job, timing_core, timing_started);
#endif
#elif BR_AUDIO_FUSION_EWMA_SCHEDULER
        if (br_audio_source_fx_fusion_active) {
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
            job->duration_ticks = timing_finished - timing_started;
#else
            job->duration_ticks = br_audio_job_timing_now() - timing_started;
#endif
            job->executor_core = timing_core;
        }
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
        job->failure_profile_flags |= BR_AUDIO_FAILURE_JOB_CALLBACK_RETURNED;
#endif
        return 1u;
    }
    br_engine_source_part(job->part, job->output, job->key, job->frames,
                          job->lane_mask ? job->lane_mask : BR_DRUM_ALL_MASK);
    BR_TRACE_STAMP(BR_TS_JSRC + tj);
    BR_TRACE_STAMP(BR_TS_JEND + tj);
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    if (job->failure_profile_stage_flags &
        BR_AUDIO_FAILURE_STAGE_ACTIVE_VALID) {
        timing_finished = br_audio_job_timing_now();
        br_audio_failure_profile_stage_end(
            job, BR_AUDIO_FAILURE_STAGE_ID_SOURCE,
            BR_AUDIO_FAILURE_STAGE_SOURCE_DONE, timing_finished);
    }
#endif
#if BR_AUDIO_FUSION_STAGE_TIMING_DIAG
    br_audio_job_timing_stage_end(job->part, timing_core, stage_started, 0u);
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
    br_audio_job_timing_job_end_at(job, timing_core, timing_started,
                                   timing_finished);
#else
    br_audio_job_timing_job_end(job, timing_core, timing_started);
#endif
#elif BR_AUDIO_FUSION_EWMA_SCHEDULER
    if (br_audio_source_fx_fusion_active) {
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        job->duration_ticks = timing_finished - timing_started;
#else
        job->duration_ticks = br_audio_job_timing_now() - timing_started;
#endif
        job->executor_core = timing_core;
    }
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
    job->failure_profile_flags |= BR_AUDIO_FAILURE_JOB_CALLBACK_RETURNED;
#endif
    return 1u;
}

#define BR_AUDIO_SOURCE_DRAIN_TICKS \
    BR_AUDIO_HALF_DEADLINE_TICKS

static uint32_t br_audio_source_now(void)
{
#if defined(FM1_DEVICE)
    return fm1_ticks();
#elif defined(BR_SOURCE_QUEUE_TEST)
    extern uint32_t br_audio_source_test_ticks(void);
    return br_audio_source_test_ticks();
#else
    return 0u;
#endif
}

/* Read-only queue telemetry for the private 0x87 failure snapshot. The
 * counters are aligned 32-bit words; callers use it after worker abort/hold.
 * `now` is sampled last so the saved deadline can be compared with it. */
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS || defined(BR_SOURCE_QUEUE_TEST)
void br_audio_source_diagnostic_snapshot(uint32_t out[4])
{
    if (!out) return;
    out[0] = br_audio_source_queue.count;
    out[1] = br_audio_source_queue.completed;
    out[2] = br_audio_source_queue.deadline_tick;
    out[3] = br_audio_source_now();
}
#endif

#if ((defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST)) && \
     (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)) || \
    defined(BR_SOURCE_QUEUE_TEST)
/* Return the CPU0-sealed cost estimates in part-major A/B order. The command
 * caller masks the audio IRQ around this copy, preventing a mixed-batch read.
 * This getter owns no additional storage. */
void br_audio_source_cost_diagnostic_snapshot(uint32_t out[8])
{
    uint32_t p;
    if (!out) return;
    for (p = 0u; p < BR_PARTS; ++p) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        if (br_mode[p] == 4u) {
            out[2u * p] = br_diagnostic_source_cost[p][0] +
                          br_diagnostic_source_cost[p][1];
            out[2u * p + 1u] = br_diagnostic_source_cost[p][2] +
                              br_diagnostic_source_cost[p][3];
        } else
#endif
        {
        out[2u * p] = br_diagnostic_source_cost[p][0];
        out[2u * p + 1u] = br_diagnostic_source_cost[p][1];
        }
    }
}
#endif

#if defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST) || \
    defined(BR_SOURCE_QUEUE_TEST)
/* Publish the completed source batch's measured per-job costs. Four-way kit
 * queue jobs are lane-specific, so keep each lane's timing in its matching
 * slot; the snapshot API combines lanes into pair totals for diagnostics. */
BR_POLY_COLD static void br_audio_publish_source_cost_diagnostics(void)
{
    uint32_t p;
    for (p = 0u; p < BR_PARTS; ++p) {
        uint32_t a = br_diagnostic_part_synth_ticks[p][0];
        uint32_t b = br_diagnostic_part_synth_ticks[p][1];
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        if (br_mode[p] == 4u) {
            uint32_t lane;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                br_diagnostic_source_cost[p][lane] =
                    br_diagnostic_part_synth_ticks[p][lane];
        } else {
            br_diagnostic_source_cost[p][0] = a;
            br_diagnostic_source_cost[p][1] = b;
        }
#else
        br_diagnostic_source_cost[p][0] = a;
        br_diagnostic_source_cost[p][1] = b;
#endif
    }
}
#endif

static uint32_t br_audio_source_deadline_expired(void)
{
#if defined(FM1_DEVICE) || defined(BR_SOURCE_QUEUE_TEST)
    return (int32_t)(br_audio_source_now() - br_audio_source_queue.deadline_tick) >= 0;
#else
    return 0u;
#endif
}

/* With an asynchronous queue owner, a worker that finds no ready job can
 * return to its caller: the core still executing the claimed predecessor
 * will rescan after publishing completion, and the caller joins both cores
 * before finalization. This avoids polling the timer and queue lock while no
 * dependency can advance on this core. */
static uint32_t br_audio_source_queue_wait_policy(void)
{
    if (br_audio_source_fx_fusion_active) return 0u;
    return 1u;
}

static uint32_t br_audio_source_remaining_ticks(void)
{
#if defined(FM1_DEVICE) || defined(BR_SOURCE_QUEUE_TEST)
    uint32_t now = br_audio_source_now();
    return (int32_t)(br_audio_source_queue.deadline_tick - now) > 0 ?
        br_audio_source_queue.deadline_tick - now : 1u;
#else
    return BR_AUDIO_SOURCE_DRAIN_TICKS;
#endif
}

/* The half cutoff may be absolute (pipeline mode) or relative (legacy mode).
 * Both worker joins must honor the budget left after CPU0 has run its batch. */
static uint32_t br_audio_source_join_timeout_ticks(void)
{
    return br_audio_source_remaining_ticks();
}

static uint32_t br_audio_source_queue_lock(void)
{
    while (!br_audio_source_deadline_expired())
        if (fm1_fault_owner_try_acquire(&br_audio_source_queue.lock)) return 1u;
    return 0u;
}

/* Successful callbacks must be retired even after the soft audio cutoff.
 * This lock never waits past the original hard cutoff and still attempts it
 * once on the first expired observation. A stopped timer is independently
 * bounded; failure leaves the claimed job unpublished and contained. */
#ifndef BR_AUDIO_RETIRE_LOCK_SPINS
#define BR_AUDIO_RETIRE_LOCK_SPINS 0x500000u
#endif
static uint32_t br_audio_source_retire_lock(uint32_t hard_deadline)
{
    uint32_t spins = 0u;
    for (;;) {
        uint32_t expired = (int32_t)(br_audio_source_now() - hard_deadline) >= 0;
#if defined(BR_PUBLICATION_TEST)
        { extern void br_audio_source_test_retire_probe(uint32_t expired);
          br_audio_source_test_retire_probe(expired); }
#endif
        if (fm1_fault_owner_try_acquire(&br_audio_source_queue.lock)) return 1u;
        if (expired || ++spins >= BR_AUDIO_RETIRE_LOCK_SPINS) return 0u;
    }
}

static void br_audio_source_queue_unlock(void)
{
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
    br_audio_source_queue.lock = 0u;
    fm1_memory_publish_sync();
#else
    __sync_lock_release(&br_audio_source_queue.lock);
#endif
}

static void br_audio_source_publish(void)
{
#if defined(FM1_DEVICE)
    fm1_memory_publish_sync();
#else
    __sync_synchronize();
#endif
}

/* ID4 receives only this resident queue. Validate the published descriptor
 * graph before it runs FX or source work; a mailbox cannot select another
 * queue, callback, or frame. */
static uint32_t br_audio_job_dependencies_valid(
    const br_audio_source_job_t *job, uint32_t index)
{
    const uint32_t predecessors[4] = {
        job->predecessor, job->predecessor2,
        job->predecessor3, job->predecessor4
    };
    uint32_t i;
    for (i = 0u; i < 4u; ++i)
        if (predecessors[i] != UINT32_MAX && predecessors[i] >= index)
            return 0u;
    if (job->kind != BR_AUDIO_JOB_KIT_FINALIZE &&
        (job->predecessor2 != UINT32_MAX ||
         job->predecessor3 != UINT32_MAX ||
         job->predecessor4 != UINT32_MAX)) return 0u;
    return 1u;
}

static uint32_t br_audio_kit_finalize_graph_valid(
    const br_audio_source_job_t *job)
{
    const uint32_t predecessors[4] = {
        job->predecessor, job->predecessor2,
        job->predecessor3, job->predecessor4
    };
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
    const uint32_t expected = BR_DRUM_LANES;
#else
    const uint32_t expected = 2u;
#endif
    uint32_t i, lanes = 0u;
    for (i = 0u; i < expected; ++i) {
        const br_audio_source_job_t *source;
        uint32_t lane_mask;
        if (predecessors[i] == UINT32_MAX) return 0u;
        source = &br_audio_source_jobs[predecessors[i]];
        lane_mask = source->lane_mask & BR_DRUM_ALL_MASK;
        if (source->kind != BR_AUDIO_JOB_SOURCE ||
            source->part != job->part || source->frames != job->frames ||
            !lane_mask || (lanes & lane_mask)) return 0u;
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        if (lane_mask != (1u << i)) return 0u;
#else
        if (lane_mask != (i == 0u ? BR_KIT_LANES_A : BR_KIT_LANES_B))
            return 0u;
#endif
        lanes |= lane_mask;
    }
    for (i = expected; i < BR_DRUM_LANES; ++i)
        if (predecessors[i] != UINT32_MAX) return 0u;
    return lanes == BR_DRUM_ALL_MASK;
}

static uint32_t br_audio_job_dependencies_done(
    const br_audio_source_job_t *job, uint32_t count)
{
    const uint32_t predecessors[4] = {
        job->predecessor, job->predecessor2,
        job->predecessor3, job->predecessor4
    };
    uint32_t i;
    for (i = 0u; i < 4u; ++i) {
        uint32_t predecessor = predecessors[i];
        /* Most jobs have no predecessors. Keep the four empty slots
         * on the fall-through path of the unrolled PI32 loop. */
        if (__builtin_expect(predecessor != UINT32_MAX, 0) &&
            (predecessor >= count ||
             br_audio_source_jobs[predecessor].state != 2u)) return 0u;
    }
    return 1u;
}

uint32_t br_audio_worker_source_queue_context_valid(void *opaque_queue)
{
    uint32_t i, count;
    if (opaque_queue != &br_audio_source_queue) return 0u;
    count = br_audio_source_queue.count;
    /* CPU0 is allowed to start draining immediately after submission. The
     * lock, completion count, and job states are therefore live ownership
     * fields, not publication invariants; only validate the immutable graph. */
    if (!count || count > BR_AUDIO_MAX_SOURCE_JOBS) return 0u;
    for (i = 0; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->part >= BR_PARTS || !job->frames ||
            job->frames > BR_BLOCK || !job->output ||
            !br_audio_job_dependencies_valid(job, i) ||
            (job->kind == BR_AUDIO_JOB_KIT_FINALIZE &&
             !br_audio_kit_finalize_graph_valid(job)))
            return 0u;
    }
    if (br_audio_source_queue.fixed_plan_active) {
        uint32_t seen[2] = {0u, 0u};
        uint32_t assigned[2] = {0u, 0u};
        uint32_t core;
        for (i = 0u; i < count; ++i) {
            const br_audio_source_job_t *job = &br_audio_source_jobs[i];
            uint32_t bit;
            if (job->fixed_plan_core >= 2u || job->fixed_plan_order >= 32u)
                return 0u;
            bit = 1u << job->fixed_plan_order;
            if (seen[job->fixed_plan_core] & bit) return 0u;
            seen[job->fixed_plan_core] |= bit;
            ++assigned[job->fixed_plan_core];
        }
        for (core = 0u; core < 2u; ++core) {
            uint32_t count_for_core = br_audio_source_queue.fixed_plan_count[core];
            uint32_t mask;
            if (count_for_core > 32u) return 0u;
            mask = count_for_core == 32u ? UINT32_MAX :
                ((1u << count_for_core) - 1u);
            if (assigned[core] != count_for_core || seen[core] != mask)
                return 0u;
        }
    }
    return 1u;
}

static uint32_t br_audio_source_queue_select_ready(uint32_t count,
                                                  uint32_t current_core,
                                                  uint32_t *deadline_hit)
{
    uint32_t i, selected = UINT32_MAX, selected_cost = 0u;
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
    uint32_t affinity_selected = UINT32_MAX, affinity_cost = 0u;
    uint32_t finalizer_selected = UINT32_MAX, finalizer_cost = 0u;
#endif
    if (deadline_hit) *deadline_hit = 0u;
    for (i = 0u; i < count; ++i) {
        br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->state != 0u ||
            !br_audio_job_dependencies_done(job, count))
            continue;
        if (br_audio_source_fx_fusion_active) {
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
            if (__builtin_expect(job->kind == BR_AUDIO_JOB_KIT_FINALIZE, 0)) {
                if (finalizer_selected == UINT32_MAX ||
                    job->cost_hint > finalizer_cost) {
                    finalizer_selected = i;
                    finalizer_cost = job->cost_hint;
                }
            } else {
                if (job->cost_hint > selected_cost) {
                    selected = i;
                    selected_cost = job->cost_hint;
                } else if (selected == UINT32_MAX) {
                    /* The first ready job can have zero cost. Keep the
                     * first index on ties, including that case. */
                    selected = i;
                }
                if (job->affinity_core == current_core && current_core < 2u &&
                    (affinity_selected == UINT32_MAX ||
                     job->cost_hint > affinity_cost)) {
                    affinity_selected = i;
                    affinity_cost = job->cost_hint;
                }
            }
#else
            if (selected == UINT32_MAX || job->cost_hint > selected_cost) {
                selected = i;
                selected_cost = job->cost_hint;
            }
#endif
        } else {
            if (br_audio_source_deadline_expired()) {
                if (deadline_hit) *deadline_hit = 1u;
                return UINT32_MAX;
            }
            selected = i;
            break;
        }
    }
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
    /* A ready kit finalizer is the end of the queue's longest dependency
     * chain, so schedule it before unrelated whole-track jobs. Otherwise
     * retain global LPT ordering unless a same-core job is within 25% of the
     * largest ready cost; this gives affinity without pinning an imbalanced
     * core to a much cheaper job. */
    if (finalizer_selected != UINT32_MAX) return finalizer_selected;
#if BR_AUDIO_SHARED_FX_LONGEST_READY
    /* Keep LPT when affinity would replace a strictly longer independent
     * shared-FX job with a shorter ready track-FX tail. Dependencies and
     * finalizer priority are unchanged. Cost ties retain ordinary affinity. */
    if (selected != UINT32_MAX && affinity_selected != UINT32_MAX &&
        br_audio_source_jobs[selected].kind == BR_AUDIO_JOB_SHARED_REVERB &&
        br_audio_source_jobs[affinity_selected].kind == BR_AUDIO_JOB_TRACK_FX &&
        selected_cost > affinity_cost)
        return selected;
#endif
    if (affinity_selected != UINT32_MAX &&
        (selected == UINT32_MAX ||
         affinity_cost >= selected_cost - selected_cost / 4u))
        return affinity_selected;
#else
    (void)current_core;
#endif
    return selected;
}


#if defined(BR_SOURCE_QUEUE_TEST) && BR_AUDIO_FUSION_EWMA_SCHEDULER
uint32_t br_audio_source_test_select_ready(uint32_t current_core)
{
    uint32_t deadline_hit;
    return br_audio_source_queue_select_ready(br_audio_source_queue.count,
                                              current_core, &deadline_hit);
}
#endif

static uint32_t br_audio_fixed_plan_add_checked(uint32_t a, uint32_t b,
                                                uint32_t *sum)
{
    if (!sum || a > UINT32_MAX - b) return 0u;
    *sum = a + b;
    return 1u;
}

#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
BR_POLY_COLD static uint32_t br_audio_foreground_fixed8_key(
    uint32_t frames, uint32_t kit_part, const uint32_t role_desc[8])
{
    uint32_t key = 2166136261u, i;
    key = (key ^ frames) * 16777619u;
    key = (key ^ kit_part) * 16777619u;
    for (i = 0u; i < 8u; ++i)
        key = (key ^ role_desc[i]) * 16777619u;
    return key;
}

BR_POLY_COLD static void br_audio_foreground_fixed8_publish(
    uint32_t frames, uint32_t kit_part, uint32_t ready_queue_makespan,
    const uint32_t role_desc[8], const uint32_t independent_cost[7][2],
    const uint32_t finalizer_cost[2])
{
    br_audio_foreground_fixed8_dto_t *dto = &br_audio_foreground_fixed8_dto;
    uint32_t i, core;
    if (br_audio_foreground_fixed8_state != BR_AUDIO_FOREGROUND_FIXED8_FREE)
        return;
    dto->sequence = ++br_audio_foreground_fixed8_next_sequence;
    if (!dto->sequence) dto->sequence = ++br_audio_foreground_fixed8_next_sequence;
    dto->epoch = br_audio_foreground_fixed8_epoch;
    dto->frames = frames;
    dto->kit_part = kit_part;
    dto->ready_queue_makespan = ready_queue_makespan;
    for (i = 0u; i < 8u; ++i) dto->role_desc[i] = role_desc[i];
    dto->workclass_key = br_audio_foreground_fixed8_key(
        frames, kit_part, role_desc);
    for (i = 0u; i < 7u; ++i)
        for (core = 0u; core < 2u; ++core)
            dto->independent_cost[i][core] = independent_cost[i][core];
    for (core = 0u; core < 2u; ++core)
        dto->finalizer_cost[core] = finalizer_cost[core];
    RING_PUBLISH();
    if (dto->epoch != br_audio_foreground_fixed8_epoch) return;
    br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_INPUT;
    RING_PUBLISH();
}

BR_POLY_COLD static uint32_t br_audio_foreground_fixed8_score(
    const uint8_t core_for_job[8], const uint8_t order_for_job[8],
    const uint8_t count_for_core[2],
    const uint32_t independent_cost[7][2], const uint32_t finalizer_cost[2],
    uint32_t *makespan_out)
{
    uint32_t lane_load[2] = {0u, 0u}, track_load[2] = {0u, 0u};
    uint32_t lane_count[2] = {0u, 0u}, lane_last_order[2] = {0u, 0u};
    uint32_t seen[2] = {0u, 0u}, assigned[2] = {0u, 0u};
    uint32_t track_cost[3], track_core[3], track_order[3];
    uint32_t finalizer_core = UINT32_MAX, finalizer_order = UINT32_MAX, job;
    for (job = 0u; job < 8u; ++job) {
        const uint32_t core = core_for_job[job];
        const uint32_t order = order_for_job[job];
        uint32_t *load;
        uint32_t cost;
        if (core >= 2u || order >= 8u || (seen[core] & (1u << order)))
            return 0u;
        seen[core] |= 1u << order;
        ++assigned[core];
        if (job < 4u) {
            load = &lane_load[core];
            cost = independent_cost[job][core];
            ++lane_count[core];
            if (order > lane_last_order[core]) lane_last_order[core] = order;
        } else if (job < 7u) {
            load = &track_load[core];
            cost = independent_cost[job][core];
            track_cost[job - 4u] = cost;
            track_core[job - 4u] = core;
            track_order[job - 4u] = order;
        } else {
            finalizer_core = core;
            finalizer_order = order;
            continue;
        }
        if (!cost || !br_audio_fixed_plan_add_checked(*load, cost, load))
            return 0u;
    }
    if (finalizer_core >= 2u || assigned[0] != count_for_core[0] ||
        assigned[1] != count_for_core[1] ||
        !count_for_core[0] || !count_for_core[1] ||
        count_for_core[0] + count_for_core[1] != 8u ||
        seen[0] != ((1u << count_for_core[0]) - 1u) ||
        seen[1] != ((1u << count_for_core[1]) - 1u) ||
        !finalizer_cost[finalizer_core]) return 0u;
    {
        const uint32_t other = finalizer_core ^ 1u;
        uint32_t pre_tracks = 0u, post_tracks = 0u;
        uint32_t lane_ready = lane_load[0] > lane_load[1] ?
            lane_load[0] : lane_load[1];
        uint32_t owner_ready, final_start, final_end, owner_end;
        uint32_t other_end, span, i;
        if (lane_count[finalizer_core] &&
            finalizer_order <= lane_last_order[finalizer_core]) return 0u;
        for (i = 0u; i < 2u; ++i) {
            if (lane_count[i]) {
                uint32_t first_track = UINT32_MAX, j;
                for (j = 0u; j < 3u; ++j)
                    if (track_core[j] == i && track_order[j] < first_track)
                        first_track = track_order[j];
                if (first_track <= lane_last_order[i]) return 0u;
            }
        }
        for (i = 0u; i < 3u; ++i) {
            if (track_core[i] == finalizer_core) {
                uint32_t *bucket = track_order[i] < finalizer_order ?
                    &pre_tracks : &post_tracks;
                if (!br_audio_fixed_plan_add_checked(*bucket, track_cost[i],
                                                     bucket)) return 0u;
            }
        }
        if (!br_audio_fixed_plan_add_checked(lane_load[finalizer_core],
                pre_tracks, &owner_ready) ||
            !br_audio_fixed_plan_add_checked(lane_load[other],
                track_load[other], &other_end)) return 0u;
        final_start = lane_ready > owner_ready ? lane_ready : owner_ready;
        if (!br_audio_fixed_plan_add_checked(final_start,
                finalizer_cost[finalizer_core], &final_end) ||
            !br_audio_fixed_plan_add_checked(final_end, post_tracks,
                &owner_end)) return 0u;
        span = owner_end > other_end ? owner_end : other_end;
        if (!span) return 0u;
        *makespan_out = span;
    }
    return 1u;
}

BR_POLY_COLD static uint32_t br_audio_foreground_fixed8_take_candidate(
    uint32_t frames, uint32_t kit_part, uint32_t ready_queue_makespan,
    const uint32_t role_desc[8], const uint32_t independent_cost[7][2],
    const uint32_t finalizer_cost[2], uint8_t core_for_job[8],
    uint8_t order_for_job[8], uint8_t count_for_core[2],
    uint32_t *predicted_makespan)
{
    br_audio_foreground_fixed8_dto_t candidate;
    uint32_t i, span;
    if (br_audio_foreground_fixed8_state != BR_AUDIO_FOREGROUND_FIXED8_RESULT)
        return 0u;
    candidate = br_audio_foreground_fixed8_dto;
    RING_PUBLISH();
    br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_FREE;
    RING_PUBLISH();
    if (!candidate.sequence || candidate.epoch != br_audio_foreground_fixed8_epoch ||
        candidate.frames != frames || candidate.kit_part != kit_part ||
        candidate.workclass_key != br_audio_foreground_fixed8_key(
            frames, kit_part, role_desc)) return 0u;
    for (i = 0u; i < 8u; ++i)
        if (candidate.role_desc[i] != role_desc[i]) return 0u;
    if (!br_audio_foreground_fixed8_score(candidate.core_for_job,
            candidate.order_for_job, candidate.count_for_core,
            independent_cost, finalizer_cost, &span)) return 0u;
    if (ready_queue_makespan <= span ||
        ready_queue_makespan - span < BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS)
        return 0u;
    for (i = 0u; i < 8u; ++i) {
        core_for_job[i] = candidate.core_for_job[i];
        order_for_job[i] = candidate.order_for_job[i];
    }
    count_for_core[0] = candidate.count_for_core[0];
    count_for_core[1] = candidate.count_for_core[1];
    *predicted_makespan = span;
    return 1u;
}

/* Called from the preemptible CPU0 main loop. Only the copied DTO is read; no
 * engine, job, UI, or worker-owned memory is touched. */
BR_POLY_COLD void br_audio_fixed8_foreground_service(void)
{
    br_audio_foreground_fixed8_dto_t snapshot;
    uint8_t core_for_job[8], order_for_job[8], count_for_core[2];
    uint32_t predicted_makespan = 0u, ok;
    if (br_audio_foreground_fixed8_state != BR_AUDIO_FOREGROUND_FIXED8_INPUT)
        return;
    br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_SOLVING;
    RING_PUBLISH();
    snapshot = br_audio_foreground_fixed8_dto;
    RING_PUBLISH();
    if (!snapshot.sequence || snapshot.epoch != br_audio_foreground_fixed8_epoch) {
        br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_FREE;
        RING_PUBLISH();
        return;
    }
#if BR_AUDIO_FIXED8_SOLVER_RAM
    {
        uint32_t (* volatile solve)(const uint32_t [7][2],
            const uint32_t [2], uint8_t [8], uint8_t [8], uint8_t [2],
            uint32_t *) = br_audio_fixed8_plan_solve;
        ok = solve(snapshot.independent_cost, snapshot.finalizer_cost,
            core_for_job, order_for_job, count_for_core, &predicted_makespan);
    }
#else
    ok = br_audio_fixed8_plan_solve(snapshot.independent_cost,
        snapshot.finalizer_cost, core_for_job, order_for_job, count_for_core,
        &predicted_makespan);
#endif
    if (!ok || !predicted_makespan ||
        count_for_core[0] + count_for_core[1] != 8u ||
        !count_for_core[0] || !count_for_core[1]) {
        br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_FREE;
        RING_PUBLISH();
        return;
    }
    for (uint32_t i = 0u; i < 8u; ++i) {
        br_audio_foreground_fixed8_dto.core_for_job[i] = core_for_job[i];
        br_audio_foreground_fixed8_dto.order_for_job[i] = order_for_job[i];
    }
    br_audio_foreground_fixed8_dto.count_for_core[0] = count_for_core[0];
    br_audio_foreground_fixed8_dto.count_for_core[1] = count_for_core[1];
    br_audio_foreground_fixed8_dto.solved_makespan = predicted_makespan;
    RING_PUBLISH();
    if (snapshot.epoch != br_audio_foreground_fixed8_epoch) {
        br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_FREE;
        RING_PUBLISH();
        return;
    }
    br_audio_foreground_fixed8_state = BR_AUDIO_FOREGROUND_FIXED8_RESULT;
    RING_PUBLISH();
}
#endif

/* The fixed two-core job plan. Here the 6-job graph: two independent kit
 * partitions, their merge, and three independent source/postprocess/FX jobs
 * (the 8-job plans follow in br_audio_fixed_plan_prepare_eight_general).
 * Every selected descriptor has one fixed owner, so workers never contend on
 * the shared queue lock. The state word remains the dependency publication. */
static uint32_t br_audio_fixed_plan_add(uint32_t a, uint32_t b)
{
    return a > UINT32_MAX - b ? UINT32_MAX : a + b;
}

static void br_audio_fixed_plan_disable(void)
{
    uint32_t i;
    br_audio_source_queue.fixed_plan_active = 0u;
    for (i = 0u; i < 2u; ++i) {
        br_audio_source_queue.fixed_plan_count[i] = 0u;
        br_audio_source_queue.fixed_plan_cursor[i] = 0u;
        br_audio_source_queue.fixed_plan_completed[i] = 0u;
    }
    for (i = 0u; i < BR_AUDIO_MAX_SOURCE_JOBS; ++i) {
        br_audio_source_jobs[i].fixed_plan_core = UINT32_MAX;
        br_audio_source_jobs[i].fixed_plan_order = UINT32_MAX;
    }
}

static uint32_t br_audio_fixed_plan_lpt_reference(
    uint32_t count, uint32_t kit_a, uint32_t kit_b, uint32_t finalizer)
{
    uint32_t independent[5], independent_count = 0u;
    uint32_t finish[BR_AUDIO_MAX_SOURCE_JOBS] = {0u};
    uint32_t load[2] = {0u, 0u};
    uint32_t i, kit_ready, best = UINT32_MAX;
    for (i = 0u; i < count; ++i) {
        uint32_t at;
        if (i == finalizer) continue;
        at = independent_count;
        while (at && br_audio_source_jobs[independent[at - 1u]].cost_hint <
                      br_audio_source_jobs[i].cost_hint) {
            independent[at] = independent[at - 1u];
            --at;
        }
        independent[at] = i;
        ++independent_count;
    }
    if (independent_count != 5u) return UINT32_MAX;
    for (i = 0u; i < independent_count; ++i) {
        uint32_t index = independent[i];
        uint32_t core = load[0] <= load[1] ? 0u : 1u;
        if (!br_audio_fixed_plan_add_checked(
                load[core], br_audio_source_jobs[index].cost_hint,
                &load[core]))
            return UINT32_MAX;
        finish[index] = load[core];
    }
    kit_ready = finish[kit_a] > finish[kit_b] ? finish[kit_a] : finish[kit_b];
    for (i = 0u; i < 2u; ++i) {
        uint32_t start = load[i] > kit_ready ? load[i] : kit_ready;
        uint32_t end;
        if (!br_audio_fixed_plan_add_checked(
                start, br_audio_source_jobs[finalizer].cost_hint, &end))
            return UINT32_MAX;
        uint32_t makespan = end > load[i ^ 1u] ? end : load[i ^ 1u];
        if (makespan < best) best = makespan;
    }
    return best;
}

#if 0
/* Exact eight-job graph: four independent kit lanes, one merge, and three
 * independent fused tracks. Keep part 0 plus the finalizer on core 0 and
 * parts 1/2 on core 1, selecting the lowest-cost two-lane split. */
static uint32_t br_audio_fixed_plan_prepare_eight_part0(uint32_t count)
{
    uint32_t lane_jobs[BR_DRUM_LANES] = {
        UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX
    };
    uint32_t track_by_part[3] = {UINT32_MAX, UINT32_MAX, UINT32_MAX};
    uint32_t finalizer = UINT32_MAX, kit_part = UINT32_MAX;
    uint32_t frames = 0u, i, best_lane_mask = 0u;
    uint32_t best_makespan = UINT32_MAX;
    uint32_t lane_a, lane_b;

    if (count != 8u) return 0u;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->part >= BR_PARTS || !job->frames ||
            job->frames > BR_BLOCK || !job->output ||
            !job->cost_hint || job->cost_hint == UINT32_MAX)
            return 0u;
        if (!frames) frames = job->frames;
        if (job->frames != frames) return 0u;
        if (job->kind == BR_AUDIO_JOB_SOURCE) {
            uint32_t lane;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                if (job->lane_mask == (1u << lane)) break;
            if (lane >= BR_DRUM_LANES || lane_jobs[lane] != UINT32_MAX ||
                job->predecessor != UINT32_MAX ||
                job->predecessor2 != UINT32_MAX ||
                job->predecessor3 != UINT32_MAX ||
                job->predecessor4 != UINT32_MAX)
                return 0u;
            if (kit_part == UINT32_MAX) kit_part = job->part;
            if (job->part != kit_part ||
                job->output != br_audio_kit_partial[0][lane] ||
                job->key != br_audio_kit_key_output(
                    job->part, lane, job->lane_mask))
                return 0u;
            lane_jobs[lane] = i;
        } else if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
            if (finalizer != UINT32_MAX) return 0u;
            finalizer = i;
        } else if (job->kind == BR_AUDIO_JOB_FUSED_TRACK) {
            if (job->part >= 3u || track_by_part[job->part] != UINT32_MAX ||
                job->lane_mask != BR_DRUM_ALL_MASK ||
                job->predecessor != UINT32_MAX ||
                job->predecessor2 != UINT32_MAX ||
                job->predecessor3 != UINT32_MAX ||
                job->predecessor4 != UINT32_MAX)
                return 0u;
            track_by_part[job->part] = i;
        } else {
            return 0u;
        }
    }
    if (kit_part < 3u || kit_part >= BR_PARTS || finalizer == UINT32_MAX ||
        br_audio_source_jobs[finalizer].part != kit_part ||
        br_audio_source_jobs[finalizer].frames != frames ||
        br_audio_source_jobs[finalizer].lane_mask != BR_DRUM_ALL_MASK ||
        !br_audio_job_dependencies_valid(&br_audio_source_jobs[finalizer],
                                         finalizer) ||
        !br_audio_kit_finalize_graph_valid(&br_audio_source_jobs[finalizer]))
        return 0u;
    for (i = 0u; i < BR_DRUM_LANES; ++i)
        if (lane_jobs[i] == UINT32_MAX) return 0u;
    for (i = 0u; i < 3u; ++i)
        if (track_by_part[i] == UINT32_MAX ||
            br_audio_source_jobs[track_by_part[i]].frames != frames)
            return 0u;

    for (lane_a = 0u; lane_a + 1u < BR_DRUM_LANES; ++lane_a) {
        for (lane_b = lane_a + 1u; lane_b < BR_DRUM_LANES; ++lane_b) {
            const uint32_t core0_mask = (1u << lane_a) | (1u << lane_b);
            uint32_t lane_load[2] = {0u, 0u};
            uint32_t lane, core0_before_finish, core1_finish;
            uint32_t final_start, final_end, makespan, valid = 1u;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
                const uint32_t owner = (core0_mask & (1u << lane)) ? 0u : 1u;
                if (!br_audio_fixed_plan_add_checked(
                        lane_load[owner],
                        br_audio_source_jobs[lane_jobs[lane]].cost_hint,
                        &lane_load[owner])) {
                    valid = 0u;
                    break;
                }
            }
            if (!valid ||
                !br_audio_fixed_plan_add_checked(
                    lane_load[0u],
                    br_audio_source_jobs[track_by_part[0]].cost_hint,
                    &core0_before_finish) ||
                !br_audio_fixed_plan_add_checked(
                    lane_load[1u],
                    br_audio_source_jobs[track_by_part[1]].cost_hint,
                    &core1_finish) ||
                !br_audio_fixed_plan_add_checked(
                    core1_finish,
                    br_audio_source_jobs[track_by_part[2]].cost_hint,
                    &core1_finish))
                continue;
            final_start = core0_before_finish > lane_load[1u] ?
                core0_before_finish : lane_load[1u];
            if (!br_audio_fixed_plan_add_checked(
                    final_start,
                    br_audio_source_jobs[finalizer].cost_hint,
                    &final_end))
                continue;
            makespan = final_end > core1_finish ? final_end : core1_finish;
            if (makespan < best_makespan) {
                best_makespan = makespan;
                best_lane_mask = core0_mask;
            }
        }
    }
    if (!best_lane_mask || best_makespan == UINT32_MAX) return 0u;

    {
        uint32_t order[2] = {0u, 0u};
        uint32_t lane;
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
            const uint32_t core = (best_lane_mask & (1u << lane)) ? 0u : 1u;
            br_audio_source_jobs[lane_jobs[lane]].fixed_plan_core = core;
            br_audio_source_jobs[lane_jobs[lane]].fixed_plan_order = order[core]++;
        }
        br_audio_source_jobs[track_by_part[0]].fixed_plan_core = 0u;
        br_audio_source_jobs[track_by_part[0]].fixed_plan_order = order[0]++;
        br_audio_source_jobs[track_by_part[1]].fixed_plan_core = 1u;
        br_audio_source_jobs[track_by_part[1]].fixed_plan_order = order[1]++;
        br_audio_source_jobs[track_by_part[2]].fixed_plan_core = 1u;
        br_audio_source_jobs[track_by_part[2]].fixed_plan_order = order[1]++;
        br_audio_source_jobs[finalizer].fixed_plan_core = 0u;
        br_audio_source_jobs[finalizer].fixed_plan_order = order[0]++;
        if (order[0] != 4u || order[1] != 4u) {
            br_audio_fixed_plan_disable();
            return 0u;
        }
        br_audio_source_queue.fixed_plan_count[0] = 4u;
        br_audio_source_queue.fixed_plan_count[1] = 4u;
        br_audio_source_queue.fixed_plan_cursor[0] = 0u;
        br_audio_source_queue.fixed_plan_cursor[1] = 0u;
        br_audio_source_queue.fixed_plan_completed[0] = 0u;
        br_audio_source_queue.fixed_plan_completed[1] = 0u;
        br_audio_source_queue.fixed_plan_active = 1u;
    }
    return 1u;
}
#endif

#if BR_AUDIO_FUSION_EWMA_SCHEDULER
BR_POLY_COLD static uint32_t br_audio_fusion_history_slot(
    const br_audio_source_job_t *job);
BR_POLY_COLD static uint32_t br_audio_fusion_job_signature(
    const br_audio_source_job_t *job);
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
static uint32_t br_audio_fusion_apply_robust_floor(
    const br_audio_source_job_t *job, uint32_t cost);
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
static uint32_t br_audio_fusion_guarded_history_cost(
    const br_audio_fusion_job_history_t *history, uint32_t core);
#endif
#endif
#endif

#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
/* The caller first validates the fixed eight-job graph: seven independent
 * lane/track jobs and one kit finalizer. Consequently only the finalizer can
 * have dependencies, and its validated predecessor set can be tested as one
 * bitmask instead of rebuilding/scanning four predecessor words for every
 * candidate job on every simulated dispatch. */
static uint32_t br_audio_fixed8_sim_select_ready(
    uint32_t count, uint32_t core, uint32_t done, uint32_t claimed,
    uint32_t finalizer, uint32_t finalizer_dependencies)
{
    uint32_t i, selected = UINT32_MAX, selected_cost = 0u;
    uint32_t affinity_selected = UINT32_MAX, affinity_cost = 0u;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (claimed & (1u << i)) continue;
        if (i == finalizer) {
            if ((done & finalizer_dependencies) == finalizer_dependencies)
                return i;
            continue;
        }
        if (selected == UINT32_MAX || job->cost_hint > selected_cost) {
            selected = i;
            selected_cost = job->cost_hint;
        }
        if (job->affinity_core == core &&
            (affinity_selected == UINT32_MAX ||
             job->cost_hint > affinity_cost)) {
            affinity_selected = i;
            affinity_cost = job->cost_hint;
        }
    }
    if (affinity_selected != UINT32_MAX &&
        (selected == UINT32_MAX ||
         affinity_cost >= selected_cost - selected_cost / 4u))
        return affinity_selected;
    return selected;
}

static uint32_t br_audio_fixed8_ready_queue_estimate(
    uint32_t count, uint32_t finalizer, uint32_t *makespan_out)
{
    uint32_t now[2] = {0u, 0u}, finish[2] = {0u, 0u};
    uint32_t running[2] = {UINT32_MAX, UINT32_MAX};
    uint32_t finalizer_dependencies = 0u;
    uint32_t claimed = 0u, done = 0u, completed = 0u, core;
    const br_audio_source_job_t *finalizer_job;
    const uint32_t predecessor[4] = {
        finalizer < count ? br_audio_source_jobs[finalizer].predecessor : UINT32_MAX,
        finalizer < count ? br_audio_source_jobs[finalizer].predecessor2 : UINT32_MAX,
        finalizer < count ? br_audio_source_jobs[finalizer].predecessor3 : UINT32_MAX,
        finalizer < count ? br_audio_source_jobs[finalizer].predecessor4 : UINT32_MAX
    };
    uint32_t i;
    if (count != 8u || !makespan_out || finalizer >= count) return 0u;
    finalizer_job = &br_audio_source_jobs[finalizer];
    if (finalizer_job->kind != BR_AUDIO_JOB_KIT_FINALIZE) return 0u;
    for (i = 0u; i < 4u; ++i) {
        if (predecessor[i] == UINT32_MAX) continue;
        if (predecessor[i] >= count) return 0u;
        finalizer_dependencies |= 1u << predecessor[i];
    }
    if (!finalizer_dependencies) return 0u;
    for (core = 0u; core < 2u; ++core) {
        const uint32_t selected = br_audio_fixed8_sim_select_ready(
            count, core, done, claimed, finalizer, finalizer_dependencies);
        if (selected != UINT32_MAX) {
            const uint32_t cost = br_audio_source_jobs[selected].cost_hint;
            if (!cost || cost == UINT32_MAX) return 0u;
            claimed |= 1u << selected;
            running[core] = selected;
            finish[core] = cost;
        }
    }
    while (completed < count) {
        uint32_t job, dispatch_core;
        if (running[0] == UINT32_MAX && running[1] == UINT32_MAX) return 0u;
        core = running[0] == UINT32_MAX ? 1u :
            running[1] == UINT32_MAX ? 0u :
            (finish[0] <= finish[1] ? 0u : 1u);
        job = running[core];
        done |= 1u << job;
        ++completed;
        now[core] = finish[core];
        running[core] = UINT32_MAX;
        for (dispatch_core = 0u; dispatch_core < 2u; ++dispatch_core) {
            uint32_t selected;
            if (running[dispatch_core] != UINT32_MAX) continue;
            selected = br_audio_fixed8_sim_select_ready(
                count, dispatch_core, done, claimed, finalizer,
                finalizer_dependencies);
            if (selected != UINT32_MAX) {
                const uint32_t cost = br_audio_source_jobs[selected].cost_hint;
                uint32_t start = now[dispatch_core];
                if (start < now[core]) start = now[core];
                if (!cost || cost == UINT32_MAX ||
                    UINT32_MAX - start < cost) return 0u;
                claimed |= 1u << selected;
                running[dispatch_core] = selected;
                now[dispatch_core] = start;
                finish[dispatch_core] = start + cost;
            }
        }
    }
    *makespan_out = now[0] > now[1] ? now[0] : now[1];
    return *makespan_out != 0u;
}

#endif

static uint32_t br_audio_fixed_plan_prepare_eight_general(uint32_t count)
{
    uint32_t lane_jobs[BR_DRUM_LANES] = {
        UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX
    };
    uint32_t track_jobs[3] = {UINT32_MAX, UINT32_MAX, UINT32_MAX};
    uint32_t finalizer = UINT32_MAX, kit_part = UINT32_MAX;
    uint32_t frames = 0u, i;
    uint32_t independent_cost[7][2], finalizer_cost[2];
    uint8_t core_for_plan_job[8], order_for_plan_job[8], plan_count[2];
    uint32_t predicted_makespan;
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    uint32_t role_desc[8];
#endif
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
    uint32_t ready_queue_makespan = 0u;
#endif

    if (count != 8u) return 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
    /* BR_IDLE_SKIP_FIXED_PLAN: a block whose jobs are all idle-class (the kit finalizer is always class 1, so it is
     * left out of the test) is not planned: the function returns 0 at its very first line, the same value and the
     * same unplanned state (fixed_plan_active stays 0: br_audio_fixed_plan_prepare called br_audio_fixed_plan_disable
     * before this, and every other decline in this function returns before it sets anything) as each of its other
     * early declines, and the block runs on the claim-once ready queue. Idle-class DTO costs are floored at 8 chunks
     * x 1,024 ticks each (br_audio_fusion_apply_robust_floor), far above their ~1,000-2,000 tick hints that make the
     * ready-queue estimate, so this planner declines such a block today anyway (ready queue <= span). */
    if (1) {
        for (i = 0u; i < count; ++i)
            if (br_audio_source_jobs[i].kind != BR_AUDIO_JOB_KIT_FINALIZE &&
                br_audio_source_jobs[i].activity_class) break;
        if (i == count) return 0u;
    }
#endif
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->part >= BR_PARTS || !job->frames ||
            job->frames > BR_BLOCK || !job->output ||
            !job->cost_hint || job->cost_hint == UINT32_MAX)
            return 0u;
        if (!frames) frames = job->frames;
        if (job->frames != frames) return 0u;
        if (job->kind == BR_AUDIO_JOB_SOURCE) {
            uint32_t lane;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
                if (job->lane_mask == (1u << lane)) break;
            if (lane >= BR_DRUM_LANES || lane_jobs[lane] != UINT32_MAX ||
                job->predecessor != UINT32_MAX ||
                job->predecessor2 != UINT32_MAX ||
                job->predecessor3 != UINT32_MAX ||
                job->predecessor4 != UINT32_MAX)
                return 0u;
            if (kit_part == UINT32_MAX) kit_part = job->part;
            if (job->part != kit_part ||
                job->output != br_audio_kit_partial[0][lane] ||
                job->key != br_audio_kit_key_output(
                    job->part, lane, job->lane_mask))
                return 0u;
            lane_jobs[lane] = i;
        } else if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
            if (finalizer != UINT32_MAX) return 0u;
            finalizer = i;
        } else if (job->kind == BR_AUDIO_JOB_FUSED_TRACK) {
            if (job->part >= 3u || track_jobs[job->part] != UINT32_MAX ||
                job->lane_mask != BR_DRUM_ALL_MASK ||
                job->predecessor != UINT32_MAX ||
                job->predecessor2 != UINT32_MAX ||
                job->predecessor3 != UINT32_MAX ||
                job->predecessor4 != UINT32_MAX)
                return 0u;
            track_jobs[job->part] = i;
        } else {
            return 0u;
        }
    }
    if (kit_part < 3u || kit_part >= BR_PARTS || finalizer == UINT32_MAX ||
        br_audio_source_jobs[finalizer].part != kit_part ||
        br_audio_source_jobs[finalizer].frames != frames ||
        br_audio_source_jobs[finalizer].lane_mask != BR_DRUM_ALL_MASK ||
        !br_audio_job_dependencies_valid(&br_audio_source_jobs[finalizer],
                                         finalizer) ||
        !br_audio_kit_finalize_graph_valid(&br_audio_source_jobs[finalizer]))
        return 0u;
    for (i = 0u; i < BR_DRUM_LANES; ++i)
        if (lane_jobs[i] == UINT32_MAX) return 0u;
    for (i = 0u; i < 3u; ++i)
        if (track_jobs[i] == UINT32_MAX ||
            br_audio_source_jobs[track_jobs[i]].frames != frames)
            return 0u;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
    if (!br_audio_fixed8_ready_queue_estimate(count, finalizer,
                                               &ready_queue_makespan)) {
        return 0u;
    }
#endif

    for (i = 0u; i < 7u; ++i) {
        const br_audio_source_job_t *job = i < BR_DRUM_LANES ?
            &br_audio_source_jobs[lane_jobs[i]] :
            &br_audio_source_jobs[track_jobs[i - BR_DRUM_LANES]];
        uint32_t core;
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
        const uint32_t slot = br_audio_fusion_history_slot(job);
        const uint32_t frame_class = job->frames >= BR_BLOCK ? 1u : 0u;
        uint32_t signature = 0u;
        uint32_t history_enabled = 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        if (job->activity_class && slot < BR_AUDIO_FUSION_HISTORY_SLOTS &&
            job->part < BR_PARTS) {
#else
        if (slot < BR_AUDIO_FUSION_HISTORY_SLOTS && job->part < BR_PARTS) {
#endif
            signature = br_audio_fusion_job_signature(job);
            history_enabled = 1u;
        }
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
        const uint32_t robust_floor =
            br_audio_fusion_apply_robust_floor(job, 0u);
#endif
        for (core = 0u; core < 2u; ++core) {
            uint32_t cost = job->cost_hint;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
            uint32_t guarded_history_hit = 0u;
#endif
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
            if (history_enabled) {
                const br_audio_fusion_job_history_t *history =
                    &br_audio_fusion_job_history[job->part][slot][frame_class];
                if (history->signature == signature &&
                    history->samples[core] && history->average_ticks[core]) {
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
                    uint32_t guarded =
                        br_audio_fusion_guarded_history_cost(history, core);
                    if (guarded) {
                        cost = guarded;
                        guarded_history_hit = 1u;
                    } else {
                        cost = history->average_ticks[core];
                    }
#else
                    cost = history->average_ticks[core];
#endif
                }
            }
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
            if (!guarded_history_hit && cost < robust_floor)
                cost = robust_floor;
#else
            if (cost < robust_floor) cost = robust_floor;
#endif
#endif
            independent_cost[i][core] = cost;
        }
    }
#if (BR_AUDIO_FUSION_EWMA_SCHEDULER || BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR)
    {
        const br_audio_source_job_t *job = &br_audio_source_jobs[finalizer];
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
        uint32_t slot = br_audio_fusion_history_slot(job);
        uint32_t frame_class = frames >= BR_BLOCK ? 1u : 0u;
        uint32_t signature = 0u;
        uint32_t history_enabled = 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        if (job->activity_class && slot < BR_AUDIO_FUSION_HISTORY_SLOTS &&
            kit_part < BR_PARTS) {
#else
        if (slot < BR_AUDIO_FUSION_HISTORY_SLOTS && kit_part < BR_PARTS) {
#endif
            signature = br_audio_fusion_job_signature(job);
            history_enabled = 1u;
        }
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
        const uint32_t robust_floor =
            br_audio_fusion_apply_robust_floor(job, 0u);
#endif
        for (i = 0u; i < 2u; ++i) {
            uint32_t cost = job->cost_hint;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
            uint32_t guarded_history_hit = 0u;
#endif
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
            if (history_enabled) {
                const br_audio_fusion_job_history_t *history =
                    &br_audio_fusion_job_history[kit_part][slot][frame_class];
                if (history->signature == signature &&
                    history->samples[i] && history->average_ticks[i]) {
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
                    uint32_t guarded =
                        br_audio_fusion_guarded_history_cost(history, i);
                    if (guarded) {
                        cost = guarded;
                        guarded_history_hit = 1u;
                    } else {
                        cost = history->average_ticks[i];
                    }
#else
                    cost = history->average_ticks[i];
#endif
                }
            }
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
            if (!guarded_history_hit && cost < robust_floor)
                cost = robust_floor;
#else
            if (cost < robust_floor) cost = robust_floor;
#endif
#endif
            finalizer_cost[i] = cost;
        }
    }
#else
    for (i = 0u; i < 2u; ++i) {
        uint32_t cost = br_audio_source_jobs[finalizer].cost_hint;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        uint32_t guarded_history_hit = 0u;
#endif
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
        uint32_t slot = br_audio_fusion_history_slot(
            &br_audio_source_jobs[finalizer]);
        uint32_t frame_class = frames >= BR_BLOCK ? 1u : 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        if (br_audio_source_jobs[finalizer].activity_class &&
            slot < BR_AUDIO_FUSION_HISTORY_SLOTS && kit_part < BR_PARTS) {
#else
        if (slot < BR_AUDIO_FUSION_HISTORY_SLOTS && kit_part < BR_PARTS) {
#endif
            const br_audio_fusion_job_history_t *history =
                &br_audio_fusion_job_history[kit_part][slot][frame_class];
            if (history->signature == br_audio_fusion_job_signature(
                    &br_audio_source_jobs[finalizer]) &&
                history->samples[i] && history->average_ticks[i]) {
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
                uint32_t guarded =
                    br_audio_fusion_guarded_history_cost(history, i);
                if (guarded) {
                    cost = guarded;
                    guarded_history_hit = 1u;
                } else {
                    cost = history->average_ticks[i];
                }
#else
                cost = history->average_ticks[i];
#endif
            }
        }
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        if (!guarded_history_hit)
            cost = br_audio_fusion_apply_robust_floor(
                &br_audio_source_jobs[finalizer], cost);
#else
        cost = br_audio_fusion_apply_robust_floor(
            &br_audio_source_jobs[finalizer], cost);
#endif
#endif
        finalizer_cost[i] = cost;
    }
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    for (i = 0u; i < 8u; ++i) {
        const uint32_t job_index = i < BR_DRUM_LANES ? lane_jobs[i] :
            i < 7u ? track_jobs[i - BR_DRUM_LANES] : finalizer;
        const br_audio_source_job_t *job = &br_audio_source_jobs[job_index];
        role_desc[i] = job_index | (job->part << 8u) |
            (job->kind << 16u) | (job->lane_mask << 24u);
    }
#endif
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    if (!br_audio_foreground_fixed8_take_candidate(frames, kit_part,
            ready_queue_makespan, role_desc, independent_cost, finalizer_cost,
            core_for_plan_job, order_for_plan_job, plan_count,
            &predicted_makespan)) {
        br_audio_foreground_fixed8_publish(frames, kit_part,
            ready_queue_makespan, role_desc, independent_cost, finalizer_cost);
        return 0u;
    }
    br_audio_foreground_fixed8_publish(frames, kit_part,
        ready_queue_makespan, role_desc, independent_cost, finalizer_cost);
#else
#if BR_AUDIO_FIXED8_SOLVER_RAM
    uint32_t (* volatile solve)(const uint32_t [7][2],
            const uint32_t [2], uint8_t [8], uint8_t [8], uint8_t [2],
            uint32_t *) = br_audio_fixed8_plan_solve;
        if (!solve(independent_cost, finalizer_cost, core_for_plan_job,
                order_for_plan_job, plan_count, &predicted_makespan) ||
            !predicted_makespan || plan_count[0] + plan_count[1] != count ||
            !plan_count[0] || !plan_count[1]) {
#else
    if (!br_audio_fixed8_plan_solve(independent_cost, finalizer_cost,
            core_for_plan_job, order_for_plan_job, plan_count,
            &predicted_makespan) || !predicted_makespan ||
        plan_count[0] + plan_count[1] != count ||
        !plan_count[0] || !plan_count[1]) {
#endif
        return 0u;
    }
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
    if (ready_queue_makespan <= predicted_makespan) {
        return 0u;
    }
    if (ready_queue_makespan - predicted_makespan <
            BR_AUDIO_FUSION_FIXED8_PLAN_MIN_GAIN_TICKS) {
        return 0u;
    }
#endif
#endif

    for (i = 0u; i < BR_DRUM_LANES; ++i) {
        br_audio_source_jobs[lane_jobs[i]].fixed_plan_core =
            core_for_plan_job[i];
        br_audio_source_jobs[lane_jobs[i]].fixed_plan_order =
            order_for_plan_job[i];
    }
    for (i = 0u; i < 3u; ++i) {
        const uint32_t plan_job = BR_DRUM_LANES + i;
        br_audio_source_jobs[track_jobs[i]].fixed_plan_core =
            core_for_plan_job[plan_job];
        br_audio_source_jobs[track_jobs[i]].fixed_plan_order =
            order_for_plan_job[plan_job];
    }
    br_audio_source_jobs[finalizer].fixed_plan_core = core_for_plan_job[7];
    br_audio_source_jobs[finalizer].fixed_plan_order = order_for_plan_job[7];
    br_audio_source_queue.fixed_plan_count[0] = plan_count[0];
    br_audio_source_queue.fixed_plan_count[1] = plan_count[1];
    br_audio_source_queue.fixed_plan_cursor[0] = 0u;
    br_audio_source_queue.fixed_plan_cursor[1] = 0u;
    br_audio_source_queue.fixed_plan_completed[0] = 0u;
    br_audio_source_queue.fixed_plan_completed[1] = 0u;
    br_audio_source_queue.fixed_plan_active = 1u;
    return 1u;
}

BR_POLY_COLD static uint32_t br_audio_fixed_plan_prepare(uint32_t count)
{
    uint32_t kit_a = UINT32_MAX, kit_b = UINT32_MAX;
    uint32_t finalizer = UINT32_MAX, tracks[3], track_count = 0u;
    uint32_t i, kit_part = UINT32_MAX, predicted_lpt, best = UINT32_MAX;
    uint32_t best_kit_core = UINT32_MAX, best_kit_track = UINT32_MAX;
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    if (count != 8u) br_audio_fixed8_foreground_invalidate();
#endif
    /* Preserve the claim-once ready queue unless the isolated fixed-eight
     * history-plan experiment is explicitly enabled. */
    if (count == 8u && !BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN) return 0u;
    if (count == 8u) return br_audio_fixed_plan_prepare_eight_general(count);
    /* br_audio_build_fusion_jobs emits one job per synth and five per
     * four-lane kit. Extra FX jobs require the standard eight-job graph.
     * Only the two-group kit can reach the six-job planner. */
    if ((BR_PRODUCT_FM1 && BR_AUDIO_FUSION_FOUR_WAY_KIT) || count != 6u) return 0u;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->part >= BR_PARTS || !job->frames ||
            job->frames > BR_BLOCK || !job->output ||
            !job->cost_hint || job->cost_hint == UINT32_MAX)
            return 0u;
        if (job->kind == BR_AUDIO_JOB_SOURCE &&
            job->lane_mask == BR_KIT_LANES_A) {
            if (kit_a != UINT32_MAX) return 0u;
            kit_a = i;
        } else if (job->kind == BR_AUDIO_JOB_SOURCE &&
                   job->lane_mask == BR_KIT_LANES_B) {
            if (kit_b != UINT32_MAX) return 0u;
            kit_b = i;
        } else if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
            if (finalizer != UINT32_MAX) return 0u;
            finalizer = i;
        } else if (job->kind == BR_AUDIO_JOB_FUSED_TRACK) {
            if (track_count >= 3u) return 0u;
            tracks[track_count++] = i;
        } else {
            return 0u;
        }
    }
    if (kit_a == UINT32_MAX || kit_b == UINT32_MAX ||
        finalizer == UINT32_MAX || track_count != 3u ||
        br_audio_source_jobs[kit_a].part != br_audio_source_jobs[kit_b].part ||
        br_audio_source_jobs[finalizer].part != br_audio_source_jobs[kit_a].part ||
        br_audio_source_jobs[finalizer].lane_mask != BR_DRUM_ALL_MASK ||
        br_audio_source_jobs[finalizer].predecessor != kit_a ||
        br_audio_source_jobs[finalizer].predecessor2 != kit_b ||
        br_audio_source_jobs[kit_a].predecessor != UINT32_MAX ||
        br_audio_source_jobs[kit_b].predecessor != UINT32_MAX ||
        br_audio_source_jobs[kit_a].predecessor2 != UINT32_MAX ||
        br_audio_source_jobs[kit_b].predecessor2 != UINT32_MAX)
        return 0u;
    kit_part = br_audio_source_jobs[kit_a].part;
    for (i = 0u; i < track_count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[tracks[i]];
        uint32_t prior;
        if (!job->frames || job->frames != br_audio_source_jobs[kit_a].frames ||
            job->lane_mask != BR_DRUM_ALL_MASK ||
            job->predecessor != UINT32_MAX ||
            job->predecessor2 != UINT32_MAX || job->part == kit_part)
            return 0u;
        for (prior = 0u; prior < i; ++prior)
            if (br_audio_source_jobs[tracks[prior]].part == job->part) return 0u;
    }
    if (!br_audio_source_jobs[kit_a].frames ||
        br_audio_source_jobs[kit_b].frames != br_audio_source_jobs[kit_a].frames ||
        br_audio_source_jobs[finalizer].frames != br_audio_source_jobs[kit_a].frames)
        return 0u;

    predicted_lpt = br_audio_fixed_plan_lpt_reference(
        count, kit_a, kit_b, finalizer);
    if (predicted_lpt == UINT32_MAX) return 0u;
    /* Try CPU1 as the kit owner first; equal predictions keep the measured
     * split convention where CPU0 carries the finalizer. */
    for (i = 0u; i < 6u; ++i) {
        uint32_t kit_core = 1u - i / 3u;
        uint32_t selected_track = i % 3u;
        uint32_t other[2], other_count = 0u, track, makespan;
        uint32_t kit_finish, kit_done, other_start, other_done;
        uint32_t other_tracks = 0u;
        uint32_t kit_track_cost = br_audio_source_jobs[tracks[selected_track]].cost_hint;
        if (!br_audio_fixed_plan_add_checked(
                br_audio_source_jobs[kit_a].cost_hint,
                br_audio_source_jobs[kit_b].cost_hint, &kit_finish))
            return 0u;
        for (track = 0u; track < 3u; ++track) {
            if (track == selected_track) continue;
            other[other_count++] = tracks[track];
            if (!br_audio_fixed_plan_add_checked(
                    other_tracks, br_audio_source_jobs[tracks[track]].cost_hint,
                    &other_tracks))
                return 0u;
        }
        if (other_count != 2u) return 0u;
        if (!br_audio_fixed_plan_add_checked(kit_finish, kit_track_cost,
                                             &kit_done))
            return 0u;
        other_start = other_tracks > kit_finish ? other_tracks : kit_finish;
        if (!br_audio_fixed_plan_add_checked(
                other_start, br_audio_source_jobs[finalizer].cost_hint,
                &other_done))
            return 0u;
        makespan = kit_done > other_done ? kit_done : other_done;
        if (makespan < best) {
            best = makespan;
            best_kit_core = kit_core;
            best_kit_track = selected_track;
        }
    }
    if (best_kit_core >= 2u || best == UINT32_MAX) return 0u;
    if (best >= predicted_lpt) {
        /* Experimental probe: after exact graph and checked-cost validation,
         * keep the best fixed 3/3 candidate even when the dynamic LPT estimate
         * predicts a lower makespan. This changes only the startup-plan gate. */
    }

    {
        uint32_t other_core = best_kit_core ^ 1u;
        uint32_t other_order = 0u, i_track;
        br_audio_source_jobs[kit_a].fixed_plan_core = best_kit_core;
        br_audio_source_jobs[kit_a].fixed_plan_order = 0u;
        br_audio_source_jobs[kit_b].fixed_plan_core = best_kit_core;
        br_audio_source_jobs[kit_b].fixed_plan_order = 1u;
        br_audio_source_jobs[tracks[best_kit_track]].fixed_plan_core = best_kit_core;
        br_audio_source_jobs[tracks[best_kit_track]].fixed_plan_order = 2u;
        for (i_track = 0u; i_track < 3u; ++i_track) {
            if (i_track == best_kit_track) continue;
            br_audio_source_jobs[tracks[i_track]].fixed_plan_core = other_core;
            br_audio_source_jobs[tracks[i_track]].fixed_plan_order = other_order++;
        }
        br_audio_source_jobs[finalizer].fixed_plan_core = other_core;
        br_audio_source_jobs[finalizer].fixed_plan_order = other_order;
        br_audio_source_queue.fixed_plan_count[best_kit_core] = 3u;
        br_audio_source_queue.fixed_plan_count[other_core] = 3u;
        br_audio_source_queue.fixed_plan_cursor[0] = 0u;
        br_audio_source_queue.fixed_plan_cursor[1] = 0u;
        br_audio_source_queue.fixed_plan_completed[0] = 0u;
        br_audio_source_queue.fixed_plan_completed[1] = 0u;
        br_audio_source_queue.fixed_plan_active = 1u;
    }
    return 1u;
}

static uint32_t br_audio_fixed_plan_dependencies_done(
    const br_audio_source_job_t *job, uint32_t count)
{
    return br_audio_job_dependencies_done(job, count);
}

static uint32_t br_audio_source_fixed_plan_run(void)
{
    uint32_t core = br_audio_job_timing_core();
    if (core >= 2u || !br_audio_source_queue.fixed_plan_active) return 0u;
    for (;;) {
        uint32_t count, cursor, i, selected = UINT32_MAX;
        br_audio_source_job_t *job;
        count = br_audio_source_queue.count;
        cursor = br_audio_source_queue.fixed_plan_cursor[core];
        if (cursor >= br_audio_source_queue.fixed_plan_count[core]) return 1u;
        for (i = 0u; i < count; ++i)
            if (br_audio_source_jobs[i].fixed_plan_core == core &&
                br_audio_source_jobs[i].fixed_plan_order == cursor) {
                selected = i;
                break;
            }
        if (selected == UINT32_MAX) return 0u;
        job = &br_audio_source_jobs[selected];
        if (job->state == 2u) return 0u; /* Never repeat a completed job. */
        if (job->state != 0u) return 0u; /* State 1 has an unresolved owner. */
        if (!br_audio_fixed_plan_dependencies_done(job, count)) {
            /* Keep dependency polling bounded after removing the loop-top
             * deadline read. Ready jobs retain the immediate preclaim gate. */
            if (br_audio_source_deadline_expired())
                return br_audio_source_publication_enabled ?
                    BR_AUDIO_QUEUE_CUTOFF_DRAINED : BR_AUDIO_QUEUE_FAILED;
            continue;
        }
        if (br_audio_source_deadline_expired())
            return br_audio_source_publication_enabled ?
                BR_AUDIO_QUEUE_CUTOFF_DRAINED : BR_AUDIO_QUEUE_FAILED;
        job->state = 1u;
        br_audio_source_publish();
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_begin(selected);
#endif
        if (!br_audio_worker_sources(job)) {
#if defined(BR_SOURCE_QUEUE_TEST)
            br_audio_source_test_end(selected);
#endif
            return 0u;
        }
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_end(selected);
#endif
        if (!br_audio_source_publication_enabled &&
            br_audio_source_deadline_expired()) return 0u;
        br_audio_source_publish();
        job->state = 2u;
        br_audio_source_publish();
        br_audio_source_queue.fixed_plan_completed[core] += 1u;
        br_audio_source_queue.fixed_plan_cursor[core] = cursor + 1u;
        br_audio_source_publish();
        if (br_audio_source_publication_enabled &&
            br_audio_source_deadline_expired())
            return BR_AUDIO_QUEUE_CUTOFF_DRAINED;
    }
}

/* Only the main core calls this after a confirmed join. Until then each core
 * publishes completion only to its own counter and the per-job state words. */
static uint32_t br_audio_fixed_plan_seal_completed(void)
{
    uint32_t completed, i;
    if (!br_audio_source_queue.fixed_plan_active) return 1u;
    if (br_audio_source_queue.fixed_plan_completed[0] !=
            br_audio_source_queue.fixed_plan_count[0] ||
        br_audio_source_queue.fixed_plan_completed[1] !=
            br_audio_source_queue.fixed_plan_count[1]) return 0u;
    completed = br_audio_source_queue.fixed_plan_completed[0] +
        br_audio_source_queue.fixed_plan_completed[1];
    if (completed != br_audio_source_queue.count) return 0u;
    for (i = 0u; i < completed; ++i)
        if (br_audio_source_jobs[i].state != 2u) return 0u;
    br_audio_source_queue.completed = completed;
    br_audio_source_publish();
    return 1u;
}

#if (defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)) || defined(BR_LATE_COMPLETION_TEST)
static uint32_t br_audio_source_late_join_valid(
    const fm1_cpu1_worker_mailbox_t *mailbox, uint32_t sequence,
    uint32_t status, uint32_t result, uint32_t expected, uint32_t faults)
{
    return mailbox && sequence && status == FM1_CPU1_WORKER_OK &&
        result == expected && !faults && mailbox->cpu_id == 1u &&
        mailbox->request_seq == sequence && mailbox->done_seq == sequence &&
        mailbox->task_id == FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH &&
        mailbox->task_context == (uint32_t)(uintptr_t)&br_audio_source_queue &&
        mailbox->result == expected;
}
#endif

static uint32_t br_audio_late_index_ok(uint32_t index, uint32_t count)
{
    if (count == 8u) return index == 7u;
    return br_audio_graph_count_ok(count) && index < count &&
        (index == 7u || br_audio_source_jobs[index].kind == BR_AUDIO_JOB_TRACK_FX ||
         br_audio_source_jobs[index].kind == BR_AUDIO_JOB_SHARED_REVERB);
}

/* Validate immutable descriptors without reading another actor's live FX
 * state. Mutable states and counters are checked separately after join. */
static BR_CONTROL_CODE uint32_t br_audio_source_graph_layout(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline)
{
#if BR_AUDIO_FUSION_FOUR_WAY_KIT && BR_AUDIO_FUSION_ONLY_BUILD
    uint32_t i, split_mask = 0u, fx_mask = 0u, previous_fx_part = 0u, reverb_seen = 0u;
    /* The exact layout checks below are stronger than the generic worker
     * descriptor checks. They fix every part, non-null buffer, frame count
     * and predecessor, including the four ordered lanes of the kit merge.
     * A fixed plan also needs the worker's assignment and order checks. */
    if (!bus || !br_audio_graph_count_ok(count) || n != BR_BLOCK ||
        BR_BLOCK != FM1_AUDIO_HALF_FRAMES || !br_audio_source_fx_fusion_active ||
        br_pipeline_enabled ||
        br_audio_source_queue.fixed_plan_active > 1u ||
        br_audio_source_queue.count != count ||
        br_audio_source_queue.deadline_tick != deadline ||
        (br_audio_source_queue.fixed_plan_active &&
         !BR_CONTROL_CALL(br_audio_worker_source_queue_context_valid, &br_audio_source_queue)))
        return 0u;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->frames != n) return 0u;
        /* Only the kit merge has more than one predecessor. */
        if (i != 7u && (job->predecessor2 & job->predecessor3 & job->predecessor4) != UINT32_MAX)
            return 0u;
        if (i < BR_DRUM_PART) {
            if (job->kind == BR_AUDIO_JOB_TRACK_SOURCE) split_mask |= 1u << i;
            if ((job->kind != BR_AUDIO_JOB_FUSED_TRACK &&
                 job->kind != BR_AUDIO_JOB_TRACK_SOURCE) || job->part != i ||
                job->output != bus[i] || job->key ||
                job->lane_mask != BR_DRUM_ALL_MASK ||
                job->predecessor != UINT32_MAX)
                return 0u;
        } else if (i < 7u) {
            uint32_t lane = i - BR_DRUM_PART;
            uint32_t mask = 1u << lane;
            if (job->kind != BR_AUDIO_JOB_SOURCE || job->part != BR_DRUM_PART ||
                job->output != br_audio_kit_partial[0][lane] ||
                job->key != br_audio_kit_key_output(BR_DRUM_PART, lane, mask) ||
                job->lane_mask != mask || job->predecessor != UINT32_MAX)
                return 0u;
        } else if (i == 7u) {
            if (job->kind != BR_AUDIO_JOB_KIT_FINALIZE ||
                job->part != BR_DRUM_PART || job->output != bus[BR_DRUM_PART] ||
                job->key || job->lane_mask != BR_DRUM_ALL_MASK ||
                job->predecessor != 3u || job->predecessor2 != 4u ||
                job->predecessor3 != 5u || job->predecessor4 != 6u)
                return 0u;
        } else if (job->kind == BR_AUDIO_JOB_SHARED_REVERB) {
            /* Shared returns are independent even when all tracks stay fused. */
            if (i != count - 1u || reverb_seen ||
                job->part != BR_DRUM_PART - 1u || job->output != bus[job->part] ||
                job->key || job->lane_mask != BR_DRUM_ALL_MASK ||
                job->predecessor != UINT32_MAX)
                return 0u;
            reverb_seen = 1u;
        } else {
            /* Split tail: one effects job per split track, in track order,
             * depending only on that track's source job. */
            uint32_t p = job->part;
            if (job->kind != BR_AUDIO_JOB_TRACK_FX || p >= BR_DRUM_PART ||
                !((split_mask >> p) & 1u) || ((fx_mask >> p) & 1u) ||
                (fx_mask && p <= previous_fx_part) ||
                job->output != bus[p] || job->key ||
                job->lane_mask != BR_DRUM_ALL_MASK || job->predecessor != p)
                return 0u;
            fx_mask |= 1u << p;
            previous_fx_part = p;
        }
    }
    return fx_mask == split_mask &&
        count == 8u + (uint32_t)__builtin_popcount(split_mask) + reverb_seen;
#else
    (void)bus; (void)n; (void)count; (void)deadline;
    return 0u;
#endif
}

BR_POLY_COLD static uint32_t br_audio_source_late_shape(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, uint32_t all_complete)
{
    uint32_t i, claimed = 0u;
    if (!BR_CONTROL_CALL(br_audio_source_graph_layout, bus, n, count, deadline) ||
        (br_audio_source_queue.fixed_plan_active && !all_complete) ||
        br_audio_source_queue.completed != count - (all_complete ? 0u : 1u))
        return 0u;
    /* Every job complete, or exactly one terminal job still claimed. */
    for (i = 0u; i < count; ++i) {
        uint32_t state = br_audio_source_jobs[i].state;
        if (state == 2u) continue;
        if (state != 1u || all_complete || claimed ||
            !br_audio_late_index_ok(i, count)) return 0u;
        claimed = 1u;
    }
    return all_complete || claimed;
}

/* Called with the queue unowned, after a confirmed source-worker join. */
BR_POLY_COLD static uint32_t br_audio_source_accept_complete_late(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, const br_audio_source_late_t *late)
{
    if (!late || !br_audio_late_index_ok(late->index, count) ||
        br_audio_source_jobs[late->index].state != 1u ||
        br_audio_source_queue.lock ||
        (int32_t)(late->cutoff_tick - deadline) < 0 ||
        (int32_t)(late->cutoff_tick - late->returned_tick) < 0 ||
        !br_audio_source_late_shape(bus, n, count, deadline, 0u) ||
        !br_audio_call_fx_fusion_complete(bus, n)) return 0u;
    /* All other actors have joined and the lock is clear. Do not retry the
     * deadline-bound lock or execute the stateful callback a second time. */
    br_audio_source_publish();
    br_audio_source_jobs[late->index].state = 2u;
    br_audio_source_queue.completed = count;
    br_audio_source_publish();
    return 1u;
}

enum { BR_AUDIO_C1_PREFLIGHT_NONE = 0u, BR_AUDIO_C1_PREFLIGHT_CLAIMED = 1u,
       BR_AUDIO_C1_PREFLIGHT_COMPLETE = 2u, BR_AUDIO_C1_PREFLIGHT_TERMINAL = 3u,
       BR_AUDIO_C1_PREFLIGHT_INVALID = 4u };
/* Match the worker wait's independent finite guard if T4 stops. This caps
 * iterations; elapsed wall time still depends on core and interrupt timing. */
#ifndef BR_AUDIO_C1_PREFLIGHT_SPINS
#define BR_AUDIO_C1_PREFLIGHT_SPINS 0x500000u
#endif
/* The soft wait has ended. Retry only a busy lock until the same absolute
 * hard cutoff used by the worker wait. At the first expired observation,
 * allow one final lock try only if this worker has already completed. */
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
/* CPU1 has accepted the source job and has not completed by the time the soft join (or the preflight)
 * gives up. A late but healthy CPU1 must not be reset: wait for its completion up to the HANG limit
 * (late_deadline + BR_AUDIO_C1_HANG_AFTER_DEADLINE_TICKS) with polls that never reset. OK means CPU1 completed
 * (the matching done_seq was acquired; it owns nothing now). TIMEOUT at the hang limit leaves the
 * reset to the common failure path below, which only resets a CPU1 that has still not completed. */
BR_POLY_COLD static uint32_t br_audio_c1_late_wait(uint32_t sequence, uint32_t late_deadline, uint32_t *result)
{
    uint32_t status = fm1_cpu1_worker_poll_until(sequence, late_deadline, result);
    if (status != FM1_CPU1_WORKER_OK && (int32_t)(br_audio_source_now() - late_deadline) >= 0)
        status = fm1_cpu1_worker_poll_until(sequence,
            late_deadline + BR_AUDIO_C1_HANG_AFTER_DEADLINE_TICKS, result);
    if (status == FM1_CPU1_WORKER_OK) status = fm1_cpu1_worker_wait(sequence, 1u, result);
    return status;
}

/* 1: CPU1 has completed this sequence's job, is idle, reported a normal result, and nothing has
 * faulted: a late join that failed validation can be dropped like any partial drop, CPU1 stays. */
BR_POLY_COLD static uint32_t br_audio_c1_late_healthy(uint32_t sequence)
{
    uint32_t result;
    if (!sequence || fm1_cpu1_worker_fault || br_engine_pipeline_uncontained_fault_get() ||
        br_audio_source_worker_fault || fm1_cpu1_worker_mailbox.cpu_id != 1u ||
        fm1_cpu1_worker_mailbox.request_seq != sequence ||
        fm1_cpu1_worker_mailbox.done_seq != sequence ||
        fm1_cpu1_worker_mailbox.state != FM1_CPU1_WORKER_READY ||
        fm1_cpu1_worker_mailbox.task_id != FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
        fm1_cpu1_worker_mailbox.task_context != (uint32_t)(uintptr_t)&br_audio_source_queue)
        return 0u;
    FM1_CPU1_WORKER_BARRIER();
    result = fm1_cpu1_worker_mailbox.result;
    return result == BR_AUDIO_QUEUE_OK || result == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
           result == BR_AUDIO_QUEUE_CUTOFF_DRAINED || result == BR_AUDIO_QUEUE_COMPLETE_LATE;
}

#endif
BR_POLY_COLD static uint32_t br_audio_source_c1_late_preflight(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, uint32_t hard_deadline,
    const volatile uint32_t *done_seq, uint32_t sequence)
{
    uint32_t valid, spins = 0u;
    if (!done_seq || !sequence || hard_deadline - deadline != FM1_AUDIO_HALF_TICKS ||
        (int32_t)(br_audio_source_now() - deadline) < 0)
        return BR_AUDIO_C1_PREFLIGHT_INVALID;
    for (;;) {
        uint32_t now = br_audio_source_now();
        uint32_t expired = (int32_t)(now - hard_deadline) >= 0;
        if (expired) {
            br_audio_source_publish();
            if (*done_seq != sequence) return BR_AUDIO_C1_PREFLIGHT_TERMINAL;
        }
        if (fm1_fault_owner_try_acquire(&br_audio_source_queue.lock)) break;
        if (expired || ++spins >= BR_AUDIO_C1_PREFLIGHT_SPINS)
            return BR_AUDIO_C1_PREFLIGHT_TERMINAL;
    }
    /* Once acquired, a bad graph is an immediate refusal, never retried. */
    if (br_audio_source_late_shape(bus, n, count, deadline, 0u))
        valid = BR_AUDIO_C1_PREFLIGHT_CLAIMED;
    else if (br_audio_source_late_shape(bus, n, count, deadline, 1u) &&
             br_audio_call_fx_fusion_complete(bus, n) &&
             br_audio_source_jobs[7].executor_core <= 1u)
        valid = BR_AUDIO_C1_PREFLIGHT_COMPLETE;
    else valid = BR_AUDIO_C1_PREFLIGHT_INVALID;
    br_audio_source_queue_unlock();
    return valid;
}

#if (defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)) || defined(BR_C1_LATE_COMPLETION_TEST)
BR_POLY_COLD static uint32_t br_audio_source_complete_watch_valid(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, const fm1_cpu1_worker_mailbox_t *mailbox,
    uint32_t sequence, uint32_t status, uint32_t result, uint32_t faults)
{
    if (br_audio_source_queue.fixed_plan_active &&
        (result != BR_AUDIO_QUEUE_OK ||
         br_audio_source_queue.fixed_plan_completed[0] !=
             br_audio_source_queue.fixed_plan_count[0] ||
         br_audio_source_queue.fixed_plan_completed[1] !=
             br_audio_source_queue.fixed_plan_count[1] ||
         br_audio_source_queue.fixed_plan_cursor[0] !=
             br_audio_source_queue.fixed_plan_count[0] ||
         br_audio_source_queue.fixed_plan_cursor[1] !=
             br_audio_source_queue.fixed_plan_count[1])) return 0u;
    if ((result != BR_AUDIO_QUEUE_OK &&
         result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
         result != BR_AUDIO_QUEUE_CUTOFF_DRAINED) ||
        !br_audio_source_late_join_valid(mailbox, sequence, status, result,
                                         result, faults) ||
        br_audio_source_queue.lock ||
        !br_audio_source_late_shape(bus, n, count, deadline, 1u) ||
        !br_audio_call_fx_fusion_complete(bus, n) ||
        br_audio_source_jobs[7].executor_core > 1u) return 0u;
#if defined(BR_C1_LATE_COMPLETION_TEST)
    { extern void br_audio_source_test_validation_boundary(void);
      br_audio_source_test_validation_boundary(); }
#endif
    return 1u;
}

/* Post-join validation for a complete or intentionally discarded partial
 * eight-job frame. This never reads any audio sample or advances DSP state. */
static uint32_t br_audio_source_joined_graph_valid(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, const fm1_cpu1_worker_mailbox_t *mailbox,
    uint32_t sequence, uint32_t status, uint32_t result, uint32_t faults,
    uint32_t *completed_out)
{
    uint32_t i, completed = 0u, mask = 0u, per_core[2] = {0u, 0u};
    if (!completed_out || br_audio_source_publication_enabled != 1u ||
        (result != BR_AUDIO_QUEUE_OK &&
         result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
         result != BR_AUDIO_QUEUE_CUTOFF_DRAINED) ||
        !br_audio_source_late_join_valid(mailbox, sequence, status, result,
                                        result, faults) ||
        br_audio_source_queue.lock ||
        !BR_CONTROL_CALL(br_audio_source_graph_layout, bus, n, count, deadline)) return 0u;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        if (job->state == 0u) {
            if (job->executor_core != UINT32_MAX || job->duration_ticks != 0u)
                return 0u;
        } else if (job->state == 2u) {
            uint32_t core = job->executor_core;
            /* Layout established that an empty first slot implies all four
             * slots are empty. Only the merge and split tails have inputs. */
            if (core > 1u || (job->predecessor != UINT32_MAX &&
                              !br_audio_job_dependencies_done(job, count)))
                return 0u;
            ++completed;
            ++per_core[core];
            /* A track's effects ran in its fused job or its split effects job. */
            if (job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
                job->kind == BR_AUDIO_JOB_TRACK_FX) mask |= 1u << job->part;
            else if (i == 7u) mask |= 1u << BR_DRUM_PART;
        } else return 0u; /* C1 or C0 still owns a claimed job */
        if (br_audio_source_queue.fixed_plan_active) {
            uint32_t core = job->fixed_plan_core;
            uint32_t cursor;
            if (core > 1u) return 0u;
            cursor = br_audio_source_queue.fixed_plan_cursor[core];
            if ((job->state == 2u &&
                 (job->executor_core != core || job->fixed_plan_order >= cursor)) ||
                (job->state == 0u && job->fixed_plan_order < cursor)) return 0u;
        }
    }
    if (br_audio_source_queue.fixed_plan_active) {
        for (i = 0u; i < 2u; ++i)
            if (br_audio_source_queue.fixed_plan_cursor[i] != per_core[i] ||
                br_audio_source_queue.fixed_plan_completed[i] != per_core[i] ||
                per_core[i] > br_audio_source_queue.fixed_plan_count[i]) return 0u;
        if (br_audio_source_queue.completed != (completed == count ? count : 0u))
            return 0u;
    } else if (br_audio_source_queue.completed != completed) return 0u;
    if (!br_audio_call_fx_fusion_matches_mask(bus, n, mask)) return 0u;
#if defined(BR_C1_LATE_COMPLETION_TEST)
    { extern void br_audio_source_test_validation_boundary(void);
      br_audio_source_test_validation_boundary(); }
#endif
    *completed_out = completed;
    return 1u;
}

BR_POLY_COLD static void br_audio_source_drop_partial(uint32_t count, uint32_t deadline,
                                         uint32_t sequence, uint32_t observed)
{
    uint32_t p;
    br_audio_source_fusion_cancel();
    /* Some post jobs did not run, so their old quiet flags are not evidence
     * that the newly consumed events left those parts quiet. */
    for (p = 0u; p < BR_PARTS; ++p) br_quiet_part[p] = 0u;
    br_audio_late_last_index = UINT32_MAX;
    br_audio_late_last_count = count;
    br_audio_late_last_deadline = deadline;
    br_audio_late_last_return = UINT32_MAX;
    br_audio_late_last_sequence = sequence;
    br_audio_late_last_cutoff = observed;
    br_audio_late_last_core = UINT32_MAX;
    ++br_audio_late_drop_count;
    ++br_audio_partial_drop_count;
    br_audio_late_render = 1u;
}

/* C0 has already returned from its successful finalizer. This check only
 * permits waiting for C1's matching ACK; publication and fusion are still
 * validated after that ACK, with the queue lock clear. */
BR_POLY_COLD static uint32_t br_audio_source_c0_late_ack_ready(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t count,
    uint32_t deadline, const fm1_cpu1_worker_mailbox_t *mailbox,
    uint32_t sequence, const br_audio_source_late_t *late)
{
    uint32_t now = br_audio_source_now();
    if (!mailbox || !sequence || mailbox->cpu_id != 1u ||
        mailbox->request_seq != sequence ||
        mailbox->task_id != FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
        mailbox->task_context != (uint32_t)(uintptr_t)&br_audio_source_queue ||
        !late || !br_audio_late_index_ok(late->index, count) ||
        (int32_t)(late->returned_tick - (deadline - FM1_AUDIO_HALF_TICKS)) < 0 ||
        (int32_t)(late->cutoff_tick - deadline) < 0 ||
        (int32_t)(late->cutoff_tick - late->returned_tick) < 0 ||
        (int32_t)(now - late->cutoff_tick) < 0 ||
        br_audio_source_jobs[late->index].executor_core != 0u ||
        br_audio_source_jobs[late->index].state != 1u ||
        !br_audio_source_late_shape(bus, n, count, deadline, 0u) ||
        !br_audio_call_fx_fusion_complete(bus, n)) return 0u;
    return 1u;
}

/* This only permits a bounded mailbox wait. It never consumes a bus: after
 * the matching join the ordinary fixed-plan seal and complete-watch still
 * validate every job, cursor, result and fusion output. */
BR_POLY_COLD static uint32_t br_audio_source_fixed_published_ready(
    uint32_t n, uint32_t count, uint32_t deadline,
    const fm1_cpu1_worker_mailbox_t *mailbox, uint32_t sequence)
{
    uint32_t i, c1_count, c1_completed, c1_cursor;
    if (!mailbox || !sequence || mailbox->cpu_id != 1u ||
        mailbox->request_seq != sequence ||
        mailbox->task_id != FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
        mailbox->task_context != (uint32_t)(uintptr_t)&br_audio_source_queue ||
        n != BR_BLOCK || BR_BLOCK != FM1_AUDIO_HALF_FRAMES || count != 8u ||
        !br_audio_source_fx_fusion_active || br_pipeline_enabled ||
        br_audio_source_queue.fixed_plan_active != 1u ||
        br_audio_source_queue.count != count ||
        br_audio_source_queue.deadline_tick != deadline ||
        br_audio_source_queue.lock) return 0u;
    br_audio_source_publish();
    if (br_audio_source_queue.fixed_plan_count[0] +
            br_audio_source_queue.fixed_plan_count[1] != count ||
        !br_audio_worker_source_queue_context_valid(&br_audio_source_queue) ||
        br_audio_source_queue.fixed_plan_completed[0] !=
            br_audio_source_queue.fixed_plan_count[0] ||
        br_audio_source_queue.fixed_plan_cursor[0] !=
            br_audio_source_queue.fixed_plan_count[0])
        return 0u;
    for (i = 0u; i < count; ++i)
        if (br_audio_source_jobs[i].state != 2u ||
            br_audio_source_jobs[i].frames != n ||
            br_audio_source_jobs[i].kind >= BR_AUDIO_JOB_KIND_COUNT) return 0u;
    /* C1 can publish its final count and cursor between these reads. Both
     * snapshots may independently be final or one behind; the joined seal
     * will require their exact final values before output is considered. */
    c1_count = br_audio_source_queue.fixed_plan_count[1];
    c1_completed = br_audio_source_queue.fixed_plan_completed[1];
#if defined(BR_C1_LATE_COMPLETION_TEST)
    { extern void br_audio_source_test_fixed_snapshot_boundary(void);
      br_audio_source_test_fixed_snapshot_boundary(); }
#endif
    c1_cursor = br_audio_source_queue.fixed_plan_cursor[1];
    if (c1_completed > c1_count || c1_cursor > c1_count ||
        c1_count - c1_completed > 1u || c1_count - c1_cursor > 1u)
        return 0u;
    br_audio_source_publish();
    return br_audio_source_queue.fixed_plan_active == 1u &&
        br_audio_source_queue.count == count && !br_audio_source_queue.lock;
}
#endif

BR_POLY_COLD static uint32_t br_audio_source_record_late(
    br_audio_source_late_t *late, uint32_t index, uint32_t count,
    uint32_t returned, uint32_t observed)
{
    if (!late || !br_audio_graph_count_ok(count) ||
        !br_audio_late_index_ok(index, count) ||
        (int32_t)(observed - br_audio_source_queue.deadline_tick) < 0)
        return BR_AUDIO_QUEUE_FAILED;
    late->index = index;
    late->returned_tick = returned;
    late->cutoff_tick = observed;
    return BR_AUDIO_QUEUE_COMPLETE_LATE;
}

/* Only submitted, full-half fused queues have a post-join complete-watch.
 * Returning success here is provisional: CPU0 must still acquire the exact
 * matching C1 completion and validate the full graph and fusion state before
 * it can consume the bus. No new work is claimed by this check. */
BR_POLY_COLD static uint32_t br_audio_source_completion_watch_eligible(
    const br_audio_source_late_t *late_out)
{
    return late_out && BR_AUDIO_C1_LATE_OWNER_KNOWN &&
        BR_AUDIO_FUSION_ONLY_BUILD && BR_AUDIO_FUSION_FOUR_WAY_KIT &&
        BR_BLOCK == FM1_AUDIO_HALF_FRAMES &&
        br_audio_source_fx_fusion_active && !br_pipeline_enabled &&
        !br_audio_source_queue.fixed_plan_active &&
        br_audio_graph_count_ok(br_audio_source_queue.count) &&
        br_audio_source_jobs[7].frames == BR_BLOCK;
}

/* The completion count advances under the queue lock only after a callback
 * returns success. Observe its publication before checking every state and
 * immutable descriptor. The later joined complete-watch is still required. */
static uint32_t br_audio_source_published_complete(
    const br_audio_source_late_t *late_out)
{
    uint32_t i, count = br_audio_source_queue.count;
    if (!br_audio_source_completion_watch_eligible(late_out) ||
        br_audio_source_queue.completed != count) return 0u;
    br_audio_source_publish();
    if (!br_audio_worker_source_queue_context_valid(&br_audio_source_queue))
        return 0u;
    for (i = 0u; i < count; ++i)
        if (br_audio_source_jobs[i].state != 2u ||
            br_audio_source_jobs[i].frames != BR_BLOCK ||
            br_audio_source_jobs[i].kind >= BR_AUDIO_JOB_KIND_LIMIT) return 0u;
    br_audio_source_publish();
    return br_audio_source_queue.count == count && br_audio_graph_count_ok(count) &&
        br_audio_source_queue.completed == count;
}

/* This status is used only at a deadline exit where this core has neither a
 * claimed callback nor a completion awaiting publication. It is provisional:
 * the owner must still join and validate the exact graph or late record. */
BR_POLY_COLD static uint32_t br_audio_source_cutoff_drained(
    const br_audio_source_late_t *late_out)
{
    if (br_audio_source_published_complete(late_out))
        return BR_AUDIO_QUEUE_PUBLISHED_COMPLETE;
    if (br_audio_source_completion_watch_eligible(late_out) &&
        br_audio_source_queue.completed < br_audio_source_queue.count)
        return BR_AUDIO_QUEUE_CUTOFF_DRAINED;
    /* It may have reached 8/8 while the first snapshot was being read. */
    if (br_audio_source_published_complete(late_out))
        return BR_AUDIO_QUEUE_PUBLISHED_COMPLETE;
    return BR_AUDIO_QUEUE_FAILED;
}

/* late_out is supplied only by the joined source-worker queue path. */
static uint32_t br_audio_source_queue_run_internal(
    uint32_t wait_for_work, br_audio_source_late_t *late_out)
{
    if (br_audio_source_queue.fixed_plan_active)
        return br_audio_source_fixed_plan_run();
    for (;;) {
        uint32_t count, selected, deadline_hit = 0u;
        uint32_t current_core = br_audio_job_timing_core();
        if (br_audio_source_deadline_expired() || !br_audio_source_queue_lock())
            return br_audio_source_cutoff_drained(late_out);
        count = br_audio_source_queue.count;
        if (br_audio_source_deadline_expired()) {
            br_audio_source_queue_unlock();
            return br_audio_source_cutoff_drained(late_out);
        }
        if (br_audio_source_queue.completed >= count) {
            uint32_t exact = br_audio_source_queue.completed == count;
            br_audio_source_queue_unlock();
            return exact;
        }
        selected = br_audio_source_queue_select_ready(count, current_core,
                                                       &deadline_hit);
        if (deadline_hit) {
            br_audio_source_queue_unlock();
            return br_audio_source_cutoff_drained(late_out);
        }
        /* The graph is capped at BR_AUDIO_MAX_SOURCE_JOBS. One deadline read
         * after this bounded scan keeps the claim cutoff while avoiding a
         * timer MMIO read for every ready candidate under the queue lock. */
        if (br_audio_source_fx_fusion_active && selected != UINT32_MAX &&
            br_audio_source_deadline_expired()) {
            br_audio_source_queue_unlock();
            return br_audio_source_cutoff_drained(late_out);
        }
        if (selected != UINT32_MAX) br_audio_source_jobs[selected].state = 1u;
        br_audio_source_queue_unlock();
        if (selected != UINT32_MAX) {
#if defined(BR_SOURCE_QUEUE_TEST)
            br_audio_source_test_begin(selected);
#endif
            if (!br_audio_worker_sources(&br_audio_source_jobs[selected])) {
#if defined(BR_SOURCE_QUEUE_TEST)
                br_audio_source_test_end(selected);
#endif
                return 0u;
            }
#if defined(BR_SOURCE_QUEUE_TEST)
            br_audio_source_test_end(selected);
#endif
            if (br_audio_source_publication_enabled && late_out) {
                uint32_t published_last;
                uint32_t hard_deadline = br_audio_source_queue.deadline_tick +
                                         FM1_AUDIO_HALF_TICKS;
                if (!br_audio_source_retire_lock(hard_deadline)) return 0u;
                if (br_audio_source_queue.count != count ||
                    br_audio_source_queue.completed >= count ||
                    br_audio_source_jobs[selected].state != 1u) {
                    br_audio_source_queue_unlock();
                    return 0u;
                }
                br_audio_source_jobs[selected].state = 2u;
                ++br_audio_source_queue.completed;
                published_last = br_audio_source_queue.completed == count;
                br_audio_source_queue_unlock();
                if (br_audio_source_deadline_expired())
                    return published_last ? BR_AUDIO_QUEUE_PUBLISHED_COMPLETE :
                                            BR_AUDIO_QUEUE_CUTOFF_DRAINED;
                if (published_last) return BR_AUDIO_QUEUE_OK;
                continue;
            }
            /* This is the existing post-callback timer read, retained as the
             * return timestamp. Only the observed final C0 kit job is eligible
             * for the separate, joined validation path. */
#if defined(FM1_DEVICE) || defined(BR_SOURCE_QUEUE_TEST)
            uint32_t returned_tick = br_audio_source_now();
            if ((int32_t)(returned_tick - br_audio_source_queue.deadline_tick) >= 0) {
                return br_audio_source_record_late(late_out, selected, count,
                                                    returned_tick, returned_tick);
            }
            if (!br_audio_source_queue_lock())
                return br_audio_source_record_late(late_out, selected, count,
                                                    returned_tick, br_audio_source_now());
            uint32_t cutoff_tick = br_audio_source_now();
            if ((int32_t)(cutoff_tick - br_audio_source_queue.deadline_tick) >= 0) {
                br_audio_source_queue_unlock();
                return br_audio_source_record_late(late_out, selected, count,
                                                    returned_tick, cutoff_tick);
            }
#else
            if (!br_audio_source_queue_lock()) return 0u;
#endif
            br_audio_source_jobs[selected].state = 2u;
            ++br_audio_source_queue.completed;
            uint32_t published_last = br_audio_source_queue.completed == count;
            br_audio_source_queue_unlock();
            if (published_last && br_audio_source_completion_watch_eligible(late_out))
                return BR_AUDIO_QUEUE_PUBLISHED_COMPLETE;
            continue;
        }
        if (!wait_for_work) return 1u;
        if (br_audio_source_deadline_expired())
            return br_audio_source_cutoff_drained(late_out);
        /* A claimed predecessor may be running on the other core. Re-scan
         * until its completion is published or the shared T4 deadline ends. */
    }
}

static uint32_t br_audio_source_queue_run(uint32_t wait_for_work)
{
    return br_audio_source_queue_run_internal(wait_for_work, 0);
}

#if (defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)) || defined(BR_C1_LATE_COMPLETION_TEST)
/* C1 writes this private record only on successful late callback completion;
 * the worker mailbox publishes its result/sequence after this function exits. */
static uint32_t br_audio_source_c1_late_publish(
    const fm1_cpu1_worker_mailbox_t *mailbox, uint32_t cpu,
    const br_audio_source_late_t *late)
{
    uint32_t sequence;
    if (!mailbox || cpu != 1u || mailbox->cpu_id != 1u || !late ||
        !br_audio_late_index_ok(late->index, br_audio_source_queue.count) ||
        br_audio_c1_late_record.valid ||
        mailbox->task_id != FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
        mailbox->task_context != (uint32_t)(uintptr_t)&br_audio_source_queue ||
        !(sequence = mailbox->request_seq) || mailbox->done_seq == sequence)
        return BR_AUDIO_QUEUE_FAILED;
    br_audio_c1_late_record.index = late->index;
    br_audio_c1_late_record.returned_tick = late->returned_tick;
    br_audio_c1_late_record.cutoff_tick = late->cutoff_tick;
    br_audio_c1_late_record.deadline = br_audio_source_queue.deadline_tick;
    br_audio_c1_late_record.sequence = sequence;
    br_audio_source_publish();
    br_audio_c1_late_record.valid = BR_AUDIO_C1_LATE_VALID;
    br_audio_source_publish();
    return BR_AUDIO_QUEUE_COMPLETE_LATE;
}

/* Called only after the matching mailbox sequence has joined successfully. */
static uint32_t br_audio_source_c1_late_read(uint32_t sequence,
    uint32_t deadline, uint32_t joined_tick, br_audio_source_late_t *late)
{
    if (!late || br_audio_c1_late_record.valid != BR_AUDIO_C1_LATE_VALID ||
        br_audio_c1_late_record.sequence != sequence ||
        br_audio_c1_late_record.deadline != deadline) return 0u;
    late->index = br_audio_c1_late_record.index;
    late->returned_tick = br_audio_c1_late_record.returned_tick;
    late->cutoff_tick = br_audio_c1_late_record.cutoff_tick;
    /* The job belongs to this queue interval and cannot finish after the
     * observed join. The hard wait rejects an absent completion at its first
     * cutoff observation, but accepts one already visible on that boundary. */
    return br_audio_late_index_ok(late->index, br_audio_source_queue.count) &&
        (int32_t)(late->returned_tick - (deadline - FM1_AUDIO_HALF_TICKS)) >= 0 &&
        (int32_t)(late->cutoff_tick - deadline) >= 0 &&
        (int32_t)(late->cutoff_tick - late->returned_tick) >= 0 &&
        (int32_t)(joined_tick - late->cutoff_tick) >= 0;
}
#endif

/* Select and run the CPU0 source path for the current audio frame. Reverse
 * mode runs the complete source queue on CPU0 while the previous-frame FX job
 * occupies CPU1, then returns immediately so the legacy fallback cannot run
 * those stateful source jobs a second time. */
static uint32_t br_audio_source_run_direct_legacy(void)
{
    uint32_t i;
    for (i = 0; i < br_audio_source_queue.count; ++i) {
        uint32_t completed;
        if (br_audio_source_deadline_expired()) return 0u;
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_begin(i);
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (br_audio_runtime_trace_chunk_active)
            fm1_runtime_trace_job_begin(i, 0u);
#endif
        completed = br_audio_worker_sources(&br_audio_source_jobs[i]);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (br_audio_runtime_trace_chunk_active)
            fm1_runtime_trace_job_end(i, 0u);
#endif
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_end(i);
#endif
        if (!completed || br_audio_source_deadline_expired()) return 0u;
    }
    return 1u;
}

static uint32_t br_audio_source_dispatch_local(uint32_t reverse_pipeline,
    uint32_t use_cpu1, uint32_t submitted)
{
    if (reverse_pipeline) return br_audio_source_queue_run(1u);
    if (use_cpu1 && submitted) return 1u;
    if (br_audio_source_legacy_mode && !br_audio_source_fx_fusion_active)
        return br_audio_source_run_direct_legacy();
    return br_audio_source_queue_run(br_audio_source_queue_wait_policy());
}

uint32_t br_audio_worker_source_batch(void *opaque_batch)
{
    if (opaque_batch == &br_audio_legacy_batches[1]) {
        br_audio_source_batch_t *batch = (br_audio_source_batch_t *)opaque_batch;
        uint32_t i;
        if (!br_audio_source_legacy_mode || !batch->count ||
            batch->count > BR_AUDIO_MAX_SOURCE_JOBS) return 0u;
        for (i = 0; i < batch->count; ++i) {
            uint32_t index = batch->job_index[i];
            if (br_audio_source_deadline_expired() ||
                index >= br_audio_source_queue.count ||
                index >= BR_AUDIO_MAX_SOURCE_JOBS) return 0u;
#if defined(BR_SOURCE_QUEUE_TEST)
            br_audio_source_test_begin(index);
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (br_audio_runtime_trace_chunk_active)
                fm1_runtime_trace_job_begin(index, 1u);
#endif
            uint32_t completed = br_audio_worker_sources(&br_audio_source_jobs[index]);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (br_audio_runtime_trace_chunk_active)
                fm1_runtime_trace_job_end(index, 1u);
#endif
#if defined(BR_SOURCE_QUEUE_TEST)
            br_audio_source_test_end(index);
#endif
            if (!completed || br_audio_source_deadline_expired()) return 0u;
        }
        return 1u;
    }
    /* Only the resident queue context is valid; job descriptors and callback
     * addresses always come from this translation unit's static storage. */
    if (opaque_batch != &br_audio_source_queue ||
        !br_audio_source_queue.count ||
        br_audio_source_queue.count > BR_AUDIO_MAX_SOURCE_JOBS) return 0u;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO) && BR_AUDIO_C1_LATE_OWNER_KNOWN
    {
        br_audio_source_late_t late = {UINT32_MAX, 0u, 0u};
        uint32_t rc = br_audio_source_queue_run_internal(
            br_audio_source_queue_wait_policy(), &late);
        if (rc != BR_AUDIO_QUEUE_COMPLETE_LATE) return rc;
        return br_audio_source_c1_late_publish(&fm1_cpu1_worker_mailbox,
            fm1_fault_diag_read_cpu_id(), &late);
    }
#elif defined(BR_C1_LATE_COMPLETION_TEST) && BR_AUDIO_C1_LATE_OWNER_KNOWN
    {
        extern const fm1_cpu1_worker_mailbox_t *br_audio_source_test_c1_mailbox(void);
        br_audio_source_late_t late = {UINT32_MAX, 0u, 0u};
        uint32_t rc = br_audio_source_queue_run_internal(
            br_audio_source_queue_wait_policy(), &late);
        if (rc != BR_AUDIO_QUEUE_COMPLETE_LATE) return rc;
        return br_audio_source_c1_late_publish(br_audio_source_test_c1_mailbox(),
                                               br_audio_job_timing_core(), &late);
    }
#else
    return br_audio_source_queue_run(br_audio_source_queue_wait_policy());
#endif
}

BR_POLY_COLD static uint32_t br_audio_source_job_cost(uint32_t index)
{
    uint32_t cost;
#if defined(FM1_DEVICE)
    const br_audio_source_job_t *job = &br_audio_source_jobs[index];
    uint32_t slot = br_audio_kit_job_slot(job->lane_mask);
    cost = br_diagnostic_source_cost[job->part][slot];
#elif defined(BR_SOURCE_BATCH_TEST)
    const br_audio_source_job_t *job = &br_audio_source_jobs[index];
    uint32_t slot = br_audio_kit_job_slot(job->lane_mask);
    cost = br_audio_source_batch_test_cost[job->part][slot];
#else
    (void)index;
    return 1024u;
#endif
    if (cost < 1024u) cost = 1024u;
    return cost;
}

#if BR_AUDIO_FUSION_EWMA_SCHEDULER
BR_POLY_COLD static uint32_t br_audio_fusion_history_slot(const br_audio_source_job_t *job)
{
    if (!job || job->kind >= BR_AUDIO_JOB_KIND_LIMIT) return UINT32_MAX;
    if (job->kind == BR_AUDIO_JOB_SOURCE) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
        uint32_t lane;
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane)
            if (job->lane_mask == (1u << lane)) return lane;
#endif
        if (job->lane_mask == BR_KIT_LANES_A) return 0u;
        if (job->lane_mask == BR_KIT_LANES_B) return 1u;
        return UINT32_MAX;
    }
    /* Synth tracks can reuse the kit lane slots. */
    static const uint8_t slot[BR_AUDIO_JOB_KIND_LIMIT] = {
        [BR_AUDIO_JOB_FUSED_TRACK] = 2u,
        [BR_AUDIO_JOB_TRACK_SOURCE] = 0u,
        [BR_AUDIO_JOB_TRACK_FX] = 1u,
        [BR_AUDIO_JOB_SHARED_REVERB] = 3u,
        [BR_AUDIO_JOB_KIT_FINALIZE] = BR_AUDIO_FUSION_HISTORY_SLOTS - 1u,
    };
    return slot[job->kind];
}

#if BR_AUDIO_FUSION_ACTIVITY_EWMA
/* Called on CPU0 after events and controls are applied but before publishing
 * the queue. This captures workload class without reading worker-owned state
 * after dispatch. The kit finalizer's reduction and FX work is present in both
 * quiet and active blocks, so it remains in the fixed-work history class. */
BR_POLY_COLD static uint32_t br_audio_fusion_job_activity_class(
    const br_audio_source_job_t *job)
{
    uint32_t p;
    if (!job || job->part >= BR_PARTS) return 1u;
    p = job->part;
    if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) return 1u;
    /* A shared ADSR is not evidence that every source lane did work. Test
     * lane-specific source activity first, while leaving fused-track jobs on
     * their historical envelope/model classification below. */
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (job->kind == BR_AUDIO_JOB_SOURCE && br_mode[p] == 4u) {
        uint32_t lane;
        void *state = br_plaits_kit_job_state(p, job->lane_mask);
        if (plaits_kit_quiet_mask(state, job->lane_mask)) return 0u;
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
            uint32_t engine_work = 0u;
            if (!(job->lane_mask & (1u << lane))) continue;
            (void)plaits_kit_lane_scheduler_state(
                state, &br_effective_sound[p], lane, &engine_work, 0);
            if (engine_work) return 1u;
        }
        /* Active bookkeeping with a voice-mask change renders only its short
         * output fade; tail_fade is likewise a small output-only path. */
        return 0u;
    }
#endif
    if (br_env[p].stage != BR_ENV_OFF) return 1u;
    if (job->kind == BR_AUDIO_JOB_SOURCE) {
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (br_mode[p] == 4u)
            return plaits_kit_quiet_mask(
                br_plaits_kit_job_state(p, job->lane_mask),
                job->lane_mask) ? 0u : 1u;
#endif
    } else if (job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
               job->kind == BR_AUDIO_JOB_TRACK_SOURCE) {
#if BR_CHORD_VOICE
        if (br_chord_work[p]) return 1u;
#endif
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        if (br_mode[p] == 3u)
            return plaits_quiet(br_dsp[p].plaits) ? 0u : 1u;
#endif
        /* Mode 0 does no oscillator render while its envelope is off. */
        if (br_mode[p] == 0u) return 0u;
    }
    /* Unknown or future work stays measured rather than being mislabeled
     * quiet and excluded from the active-cost estimator. */
    return 1u;
}

static uint32_t br_audio_fusion_activity_floor(uint32_t frames)
{
    uint32_t chunks = frames / BR_AUDIO_NATIVE_RENDER_MAX +
        ((frames % BR_AUDIO_NATIVE_RENDER_MAX) != 0u);
    if (!chunks) chunks = 1u;
    return chunks > UINT32_MAX / 1024u ? UINT32_MAX : chunks * 1024u;
}

#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
/* Conservative first-use floors scale with native render chunks rather than
 * this particular scene's preset or controls. */
static uint32_t br_audio_fusion_robust_plaits_source_chunk(uint32_t preset)
{
    uint32_t model;
    if (preset < BR_FIRST_PLAITS ||
        preset >= BR_FIRST_PLAITS + BR_PLAITS_MODEL_COUNT)
        return 4096u;
    model = preset - BR_FIRST_PLAITS;
    /* Distinguish broad engine families so the cold estimate does not erase
     * the large Modal/Harmonic/Particle cost differences after learning. */
    if (model == 20u) return 6400u; /* Modal */
    if (model == 12u) return 3500u; /* Harmonic */
    if (model == 18u) return 3800u; /* Particle */
    return 4096u;
}

BR_POLY_COLD static uint32_t br_audio_fusion_robust_activity_floor(
    const br_audio_source_job_t *job)
{
    uint32_t chunks, per_chunk = 1024u;
    if (!job || job->part >= BR_PARTS || !job->frames ||
        job->frames > BR_BLOCK) return UINT32_MAX;
    chunks = job->frames / BR_AUDIO_NATIVE_RENDER_MAX +
        ((job->frames % BR_AUDIO_NATIVE_RENDER_MAX) != 0u);
    if (!chunks) chunks = 1u;
    if (job->activity_class) {
        if (job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
            job->kind == BR_AUDIO_JOB_TRACK_SOURCE) {
            /* Model-family prior plus a conservative allowance for active
             * FX stages. */
            uint32_t source_chunk = br_mode[job->part] == 3u ?
                br_audio_fusion_robust_plaits_source_chunk(
                    br_effective_sound[job->part].preset) : 4096u;
            const br_sound_t *sound = &br_effective_sound[job->part];
            const br_fx_config_t *fx = &br_effective_fx[job->part];
            uint32_t fx_stages = (sound->delay ? 1u : 0u) +
                (sound->reverb ? 1u : 0u) +
                (fx->mod_mix ? 1u : 0u);
            if (job->kind == BR_AUDIO_JOB_TRACK_SOURCE) fx_stages = 0u;
            per_chunk = source_chunk + 512u + fx_stages * 768u;
        } else if (job->kind == BR_AUDIO_JOB_TRACK_FX) {
            const br_sound_t *sound = &br_effective_sound[job->part];
            const br_fx_config_t *fx = &br_effective_fx[job->part];
            uint32_t fx_stages = (sound->delay ? 1u : 0u) +
                (sound->reverb ? 1u : 0u) + (fx->mod_mix ? 1u : 0u) +
                (sound->drive ? 1u : 0u);
            per_chunk = 512u + fx_stages * 768u;
        } else if (job->kind == BR_AUDIO_JOB_SOURCE) {
            /* All four lanes must finish before the kit can mix. When
             * more FX jobs can move between cores, give an active lane
             * the same minimum priority as a typical dry synth source. */
            per_chunk = BR_AUDIO_FM1_SCHEDULER ? 4608u : 3584u;
        } else if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
            const br_sound_t *sound = &br_effective_sound[job->part];
            const br_fx_config_t *fx = &br_effective_fx[job->part];
            uint32_t fx_stages = (sound->delay ? 1u : 0u) +
                (sound->reverb ? 1u : 0u) +
                (fx->mod_mix ? 1u : 0u);
            per_chunk = 512u + fx_stages * 768u;
        }
    }
    return chunks > UINT32_MAX / per_chunk ? UINT32_MAX : chunks * per_chunk;
}

static uint32_t br_audio_fusion_apply_robust_floor(
    const br_audio_source_job_t *job, uint32_t cost)
{
    uint32_t floor = br_audio_fusion_robust_activity_floor(job);
    return cost < floor ? floor : cost;
}
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
/* After a matching signature has observations on a core, use its measured
 * high-water plus ceil(1/divisor) padding instead of retaining the cold prior.
 * The peak has no decay: controller/note variation within this coarse
 * signature remains represented until a signature reset. */
static uint32_t br_audio_fusion_guarded_history_cost(
    const br_audio_fusion_job_history_t *history, uint32_t core)
{
    uint32_t base, padding;
    if (!history || core >= 2u || !history->samples[core] ||
        !history->peak_ticks[core]) return 0u;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
    if (history->samples[core] <
        BR_AUDIO_FUSION_FIXED8_HISTORY_MIN_OBSERVATIONS) return 0u;
#endif
    base = history->peak_ticks[core];
    if (history->average_ticks[core] > base)
        base = history->average_ticks[core];
    padding = base / BR_AUDIO_FUSION_GUARDED_HISTORY_PAD_DIVISOR;
    if (base % BR_AUDIO_FUSION_GUARDED_HISTORY_PAD_DIVISOR) ++padding;
    if (UINT32_MAX - base < padding) return UINT32_MAX;
    return base + padding;
}
#endif
#endif
#endif

/* Source preset/mode and effect-engine choices change the work represented by
 * a job. Invalidate learned timing when those coarse cost drivers change;
 * note activity and continuously varying timbre controls remain in the same
 * model so the estimate can adapt to normal performance variation. */
BR_POLY_COLD static uint32_t br_audio_fusion_job_signature(
    const br_audio_source_job_t *job)
{
    const br_sound_t *sound;
    const br_fx_config_t *fx;
    uint32_t signature = 2166136261u;
    if (!job || job->part >= BR_PARTS) return 0u;
    sound = &br_effective_sound[job->part];
    fx = &br_effective_fx[job->part];
#define BR_FUSION_SIGNATURE_WORD(value) \
    do { signature ^= (uint32_t)(value); signature *= 16777619u; } while (0)
    BR_FUSION_SIGNATURE_WORD(br_mode[job->part]);
    BR_FUSION_SIGNATURE_WORD(sound->preset);
    BR_FUSION_SIGNATURE_WORD(job->lane_mask);
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
    BR_FUSION_SIGNATURE_WORD(BR_AUDIO_NATIVE_RENDER_MAX);
    BR_FUSION_SIGNATURE_WORD(BR_BLOCK);
    BR_FUSION_SIGNATURE_WORD(44100u);   /* the Plaits internal sample rate, once a build option */
#endif
    BR_FUSION_SIGNATURE_WORD(fx->delay_engine);
    BR_FUSION_SIGNATURE_WORD(fx->mod_engine);
#if defined(BR_FX_GLOBAL_DELAY) && BR_FX_GLOBAL_DELAY
    /* A shared-effects job may contain either or both independent effects.
     * Never reuse a reverb-only or delay-only timing for the other workload. */
    if (job->kind == BR_AUDIO_JOB_SHARED_REVERB) {
        BR_FUSION_SIGNATURE_WORD(br_audio_call_fx_shared_reverb_runs());
        BR_FUSION_SIGNATURE_WORD(br_audio_call_fx_shared_delay_runs());
    }
#endif
#if (BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE || BR_CHORD_VOICE) && \
    defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if ((job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
         job->kind == BR_AUDIO_JOB_TRACK_SOURCE) && br_mode[job->part] == 3u) {
#if BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE
        const uint32_t model = sound->preset - BR_FIRST_PLAITS;
        const int32_t active = plaits_active_engine(br_dsp[job->part].plaits);
        BR_FUSION_SIGNATURE_WORD(active == (int32_t)model ? 0u : 1u);
#endif
#if BR_CHORD_VOICE
        signature ^= br_chord_work[job->part];
#endif
    }
#endif
#if BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE
    if (job->kind == BR_AUDIO_JOB_SOURCE && br_mode[job->part] == 4u) {
        uint32_t lane;
        const void *state = br_plaits_kit_job_state(job->part,
                                                    job->lane_mask);
        /* Keep this key cheap and tied to the engine actually selected by
         * the pre-dispatch lane snapshot. Continuous controls remain in one
         * adaptive class; pending triggers and active overrides are handled
         * by the read-only lane state helper. */
        for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
            uint32_t voice = 0u;
            if (!(job->lane_mask & (1u << lane))) continue;
            (void)plaits_kit_lane_scheduler_state(
                state, sound, lane, 0, &voice);
            BR_FUSION_SIGNATURE_WORD(voice);
        }
    }
#endif
#if BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE
    if (job->kind == BR_AUDIO_JOB_FUSED_TRACK ||
        job->kind == BR_AUDIO_JOB_TRACK_FX ||
        job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
        BR_FUSION_SIGNATURE_WORD(sound->delay != 0u);
        BR_FUSION_SIGNATURE_WORD(sound->reverb != 0u);
        BR_FUSION_SIGNATURE_WORD(fx->mod_mix != 0u);
    }
#endif
#if BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE
    BR_FUSION_SIGNATURE_WORD(job->key != 0);
#endif
#undef BR_FUSION_SIGNATURE_WORD
    return signature ? signature : 1u;
}

static uint32_t br_audio_fusion_history_estimate(
    const br_audio_source_job_t *job,
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
    uint32_t snapshot_index,
#endif
    uint32_t *cost, uint32_t *affinity)
{
    uint32_t slot = br_audio_fusion_history_slot(job);
    uint32_t frame_class = job && job->frames >= BR_BLOCK ? 1u : 0u;
    uint32_t signature;
    const br_audio_fusion_job_history_t *history;
    uint32_t valid0, valid1;
    uint32_t a, b;
    if (!cost || !affinity || !job || job->part >= BR_PARTS ||
        slot >= BR_AUDIO_FUSION_HISTORY_SLOTS)
        return 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
    if (!job->activity_class) return 0u;
#endif
    history = &br_audio_fusion_job_history[job->part][slot][frame_class];
    valid0 = history->samples[0] != 0u;
    valid1 = history->samples[1] != 0u;
    if (!valid0 && !valid1) return 0u;
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
    if (snapshot_index < BR_AUDIO_MAX_SOURCE_JOBS &&
        br_audio_fusion_signature_snapshot[snapshot_index])
        signature = br_audio_fusion_signature_snapshot[snapshot_index];
    else
        signature = br_audio_fusion_job_signature(job);
#else
    signature = br_audio_fusion_job_signature(job);
#endif
    if (history->signature != signature) return 0u;
    a = history->average_ticks[0];
    b = history->average_ticks[1];
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
    *cost = valid0 && valid1 ? (a > b ? a : b) : valid0 ? a : b;
#else
    if (valid0 && valid1)
        *cost = a < b ? a + (b - a) / 2u : b + (a - b) / 2u;
    else
        *cost = valid0 ? a : b;
#endif
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
    /* Keep the measured tail cost until the source chain is priced below. */
    if (job->kind != BR_AUDIO_JOB_TRACK_FX)
        *cost = br_audio_fusion_apply_robust_floor(job, *cost);
#endif
    if (*cost < 1u) *cost = 1u;
    *affinity = history->has_last_core ? history->last_core : UINT32_MAX;
    return 1u;
}

#define BR_POST_JOIN_HISTORY_AVAILABLE 1
/* Work counters for diagnostic 0x9b: every timed job's ticks and count, per track and core,
 * so the bench can measure the work a module adds independently of how jobs are scheduled. */
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
uint32_t br_audio_work_ticks[BR_PARTS][2], br_audio_work_jobs[BR_PARTS][2];
#endif
static void br_audio_fusion_history_commit(uint32_t count)
{
    uint32_t i;
    for (i = 0u; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
        if (job->part < BR_PARTS && job->executor_core < 2u && job->duration_ticks) {
            br_audio_work_ticks[job->part][job->executor_core] += job->duration_ticks;
            ++br_audio_work_jobs[job->part][job->executor_core];
        }
#endif
        uint32_t signature;
        uint32_t core = job->executor_core;
        br_audio_fusion_job_history_t *history;
        uint32_t old, delta, adjustment;
#if BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE || \
    BR_AUDIO_FUSION_PLAITS_COLD_MODEL_SIGNATURE || \
    BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE || \
    BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE
        signature = br_audio_fusion_signature_snapshot[i];
        if (!signature) continue;
#else
        signature = br_audio_fusion_job_signature(job);
#endif
        uint32_t slot = br_audio_fusion_history_slot(job);
        uint32_t frame_class = job->frames >= BR_BLOCK ? 1u : 0u;
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        uint32_t prior_samples;
#endif
        if (slot >= BR_AUDIO_FUSION_HISTORY_SLOTS ||
            job->part >= BR_PARTS || core >= 2u ||
            !job->duration_ticks) continue;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        if (!job->activity_class) continue;
#endif
        history = &br_audio_fusion_job_history[job->part][slot][frame_class];
        if ((history->samples[0] || history->samples[1]) &&
            history->signature != signature)
            memset(history, 0, sizeof *history);
        history->signature = signature;
        old = history->average_ticks[core];
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        prior_samples = history->samples[core];
#endif
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        if (!history->samples[core] ||
            job->duration_ticks > history->peak_ticks[core])
            history->peak_ticks[core] = job->duration_ticks;
#endif
        if (!history->samples[core]) {
            history->average_ticks[core] = job->duration_ticks;
            history->samples[core] = 1u;
        } else if (job->duration_ticks >= old) {
            delta = job->duration_ticks - old;
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
            adjustment = delta / 2u;
#else
            adjustment = delta / 4u;
#endif
            if (!adjustment && delta) adjustment = 1u;
            history->average_ticks[core] = old + adjustment;
        } else {
            delta = old - job->duration_ticks;
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
            adjustment = delta / 16u;
#else
            adjustment = delta / 4u;
#endif
            if (!adjustment && delta) adjustment = 1u;
            history->average_ticks[core] = old - adjustment;
        }
#if BR_AUDIO_FUSION_FIXED8_HISTORY_PLAN
        if (prior_samples && history->samples[core] != UINT32_MAX)
            ++history->samples[core];
#endif
        history->last_core = core;
        history->has_last_core = 1u;
    }
}
#endif

/* BR_IDLE_SKIP_HINT_HISTORY: the signature snapshot (br_audio_fusion_signature_snapshot) is read only by the history
 * estimate (reached only for activity_class != 0, see below), by br_audio_fusion_history_commit (which skips a job with
 * activity_class == 0, and a job whose snapshot is not valid, with the same `continue`) and by the fixed-8 DTO (only
 * for activity_class != 0, `history_enabled`). So for an idle-class job it is dead work: the job signature (a hash of
 * about ten words, and for a kit lane job a flash C++ call, plaits_kit_lane_scheduler_state) need not be computed;
 * the snapshot is left invalid, which is how it already reads before it is computed. */
static void br_audio_fusion_cost_hints(uint32_t count)
{
    uint32_t i;
    for (i = 0u; i < count; ++i) {
        br_audio_source_job_t *job = &br_audio_source_jobs[i];
        uint32_t fx_cost = 0u;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        job->activity_class = br_audio_fusion_job_activity_class(job);
#endif
#if BR_AUDIO_FUSION_KIT_VOICE_SIGNATURE || \
    BR_AUDIO_FUSION_STAGE_ENABLE_SIGNATURE || \
    BR_AUDIO_FUSION_KEY_OUTPUT_SIGNATURE
        br_audio_fusion_signature_snapshot[i] =
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
            !job->activity_class ? 0u :
#endif
            br_audio_fusion_job_signature(job);
#endif
#if BR_AUDIO_FUSION_EWMA_SCHEDULER
        uint32_t whole_job_cost, affinity;
        job->affinity_core = UINT32_MAX;
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
        if (job->activity_class &&
            br_audio_fusion_history_estimate(job, i, &whole_job_cost, &affinity)) {
#else
        if (job->activity_class &&
            br_audio_fusion_history_estimate(job, &whole_job_cost, &affinity)) {
#endif
#else
#if BR_AUDIO_FUSION_SIGNATURE_SNAPSHOT_REUSE
        if (br_audio_fusion_history_estimate(job, i, &whole_job_cost, &affinity)) {
#else
        if (br_audio_fusion_history_estimate(job, &whole_job_cost, &affinity)) {
#endif
#endif
            job->cost_hint = whole_job_cost;
            job->affinity_core = affinity;
            continue;
        }
#endif
        if (job->kind == BR_AUDIO_JOB_TRACK_SOURCE) {
            if (!br_audio_fixed_plan_add_checked(br_audio_source_job_cost(i), 512u,
                                                 &job->cost_hint))
                job->cost_hint = UINT32_MAX;
        } else if (job->kind == BR_AUDIO_JOB_SHARED_REVERB) {
#if defined(BR_FX_GLOBAL_DELAY) && BR_FX_GLOBAL_DELAY
            uint32_t reverb = br_audio_call_fx_shared_reverb_runs() ?
                br_audio_call_fx_shared_reverb_cost() : 0u;
            uint32_t delay = br_audio_call_fx_shared_delay_runs() ?
                br_audio_call_fx_shared_delay_cost() : 0u;
            if (!br_audio_fixed_plan_add_checked(reverb, delay, &job->cost_hint) ||
                !br_audio_fixed_plan_add_checked(job->cost_hint, 256u,
                                                 &job->cost_hint))
                job->cost_hint = UINT32_MAX;
#else
            job->cost_hint = br_audio_call_fx_shared_reverb_cost() + 256u;
#endif
        } else if (job->kind == BR_AUDIO_JOB_TRACK_FX) {
            fx_cost = br_audio_call_fx_fusion_cost(job->part);
            if (!br_audio_fixed_plan_add_checked(fx_cost, 256u, &job->cost_hint))
                job->cost_hint = UINT32_MAX;
        } else if (job->kind == BR_AUDIO_JOB_FUSED_TRACK) {
            fx_cost = br_audio_call_fx_fusion_cost(job->part);
            uint32_t source_cost = br_audio_source_job_cost(i);
            if (!br_audio_fixed_plan_add_checked(source_cost, fx_cost,
                                                 &job->cost_hint) ||
                !br_audio_fixed_plan_add_checked(job->cost_hint, 512u,
                                                 &job->cost_hint))
                job->cost_hint = UINT32_MAX;
        } else if (job->kind == BR_AUDIO_JOB_KIT_FINALIZE) {
            fx_cost = br_audio_call_fx_fusion_cost(job->part);
            if (!br_audio_fixed_plan_add_checked(fx_cost, 1024u,
                                                 &job->cost_hint))
                job->cost_hint = UINT32_MAX;
        } else {
            job->cost_hint = br_audio_source_job_cost(i);
        }
#if BR_AUDIO_FUSION_ACTIVITY_EWMA
        if (job->activity_class) {
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
            uint32_t floor = br_audio_fusion_robust_activity_floor(job);
#else
            uint32_t floor = br_audio_fusion_activity_floor(job->frames);
#endif
            if (job->cost_hint < floor) job->cost_hint = floor;
        }
#endif
        if (!job->cost_hint) job->cost_hint = 1u;
    }
    /* Critical path first: a split track's source job carries its effects job's
     * cost as well, so the ready queue starts the longest chain early. The hint
     * only orders ready jobs; history learns from measured durations. */
    for (i = 8u; i < count; ++i) {
        br_audio_source_job_t *fx = &br_audio_source_jobs[i];
        br_audio_source_job_t *src;
        uint32_t tail_cost;
        if (fx->kind != BR_AUDIO_JOB_TRACK_FX || fx->predecessor >= count) continue;
        src = &br_audio_source_jobs[fx->predecessor];
        tail_cost = fx->cost_hint;
#if BR_AUDIO_FUSION_ROBUST_COST_PREDICTOR
        /* A split tail can be much shorter than its per-stage floor. Keep
         * that floor in the source chain, but when the independent return
         * is present let it compete with the measured tail. The builder
         * appends the return last. Cold tails already carry their floor. */
        if (fx->activity_class) {
            tail_cost = br_audio_fusion_apply_robust_floor(fx, tail_cost);
            if (br_audio_source_jobs[count - 1u].kind != BR_AUDIO_JOB_SHARED_REVERB)
                fx->cost_hint = tail_cost;
        }
#endif
        if (!br_audio_fixed_plan_add_checked(src->cost_hint, tail_cost,
                                             &src->cost_hint))
            src->cost_hint = UINT32_MAX;
    }
}

static void br_audio_build_source_batches(uint32_t count)
{
    uint32_t ordered[BR_AUDIO_MAX_SOURCE_JOBS];
    uint32_t i, j, load[2] = {0u, 0u};
    uint32_t cost_snapshot[BR_AUDIO_MAX_SOURCE_JOBS];
    br_audio_legacy_batches[0].count = 0u;
    br_audio_legacy_batches[1].count = 0u;
    /* The per-job estimate is immutable for this build. Read and clamp it once
     * so insertion sort and load accounting reuse the same snapshot. */
    for (i = 0; i < count; ++i)
        cost_snapshot[i] = br_audio_source_job_cost(i);
    for (i = 0; i < count; ++i) {
        uint32_t at = i;
        uint32_t cost = cost_snapshot[i];
        while (at && cost_snapshot[ordered[at - 1u]] < cost) {
            ordered[at] = ordered[at - 1u]; --at;
        }
        ordered[at] = i;
    }
    for (i = 0; i < count; ++i) {
        uint32_t index = ordered[i], core = load[0] <= load[1] ? 0u : 1u;
        br_audio_source_batch_t *batch = &br_audio_legacy_batches[core];
        uint32_t cost;
        batch->job_index[batch->count++] = index;
        cost = cost_snapshot[index];
        load[core] += cost;
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (br_audio_runtime_trace_chunk_active) {
            const br_audio_source_job_t *job = &br_audio_source_jobs[index];
            fm1_runtime_trace_job_metadata(index, job->part, job->lane_mask,
                                           core, cost);
        }
#endif
    }
    for (i = 0; i < 2u; ++i) {
        br_audio_source_batch_t *batch = &br_audio_legacy_batches[i];
        for (j = 1u; j < batch->count; ++j) {
            uint32_t index = batch->job_index[j], k = j;
            while (k && batch->job_index[k - 1u] > index) {
                batch->job_index[k] = batch->job_index[k - 1u]; --k;
            }
            batch->job_index[k] = index;
        }
    }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
    if (br_audio_runtime_trace_chunk_active)
        fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_ASSIGN_END);
#endif
}

#if BR_AUDIO_RUNTIME_TRACE_ENABLED
static uint32_t br_audio_runtime_trace_base_cost(uint32_t index)
{
    const br_audio_source_job_t *job = &br_audio_source_jobs[index];
    uint32_t slot = br_audio_kit_job_slot(job->lane_mask);
    uint32_t cost = job->part < BR_PARTS ?
        br_diagnostic_source_cost[job->part][slot] : 0u;
    return cost < 1024u ? 1024u : cost;
}

static void br_audio_runtime_trace_direct_assignments(uint32_t count)
{
    uint32_t i;
    fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_ASSIGN_END);
    for (i = 0; i < count; ++i) {
        const br_audio_source_job_t *job = &br_audio_source_jobs[i];
        fm1_runtime_trace_job_metadata(i, job->part, job->lane_mask, 0u,
                                       br_audio_runtime_trace_base_cost(i));
    }
}
#endif

static uint32_t br_audio_run_source_batch_cpu0(const br_audio_source_batch_t *batch)
{
    uint32_t i;
    for (i = 0; i < batch->count; ++i) {
        uint32_t index = batch->job_index[i];
        if (br_audio_source_deadline_expired() ||
            index >= br_audio_source_queue.count) return 0u;
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_begin(index);
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (br_audio_runtime_trace_chunk_active)
            fm1_runtime_trace_job_begin(index, 0u);
#endif
        uint32_t completed = br_audio_worker_sources(&br_audio_source_jobs[index]);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (br_audio_runtime_trace_chunk_active)
            fm1_runtime_trace_job_end(index, 0u);
#endif
#if defined(BR_SOURCE_QUEUE_TEST)
        br_audio_source_test_end(index);
#endif
        if (!completed || br_audio_source_deadline_expired()) return 0u;
    }
    return 1u;
}
#endif

/* The merged kit row has already been saturated to int16. The bias
 * truncates negative products toward zero, matching br_filter_mul_q15.
 * The unsaturated detector can contain both a hit and a retrigger tail,
 * so keep its product wide. Both paths take a Q15 envelope in 0..32767. */
static inline int32_t br_kit_sample_gain(int32_t x, uint32_t amp)
{
    return (x * (int32_t)amp + (x < 0 ? 32767 : 0)) >> 15;
}

static inline int32_t br_kit_key_gain(int32_t x, uint32_t amp)
{
    return (int32_t)(((int64_t)x * (int32_t)amp) / 32768);
}

/* At maximum sustain, truncate x * (32767/32768) toward zero.
 * For negative x this is x - floor(x/32768). For nonnegative x,
 * x - ceil(x/32768) equals (x - 1) - floor((x - 1)/32768).
 * The same shift works for the detector's entire signed range. */
static inline int32_t br_kit_full_gain(int32_t x)
{
    int32_t adjusted = x - (x >= 0);
    return adjusted - (adjusted >> 15);
}

/* The synth row still holds the signed 16-bit oscillator here. The gain
 * stays at or below 32768, including after calibration. Truncate toward
 * zero before restoring the calibration's power of two. */
static inline int32_t br_env_sample_gain(int32_t x, int32_t gain, uint32_t shift)
{
    return (int32_t)((uint32_t)(x * gain / 32768) << shift);
}

static inline int32_t br_env_amp_gain(int32_t sample, uint32_t amp, int32_t gain, uint32_t shift)
{
    return br_env_sample_gain((sample * (int32_t)amp) >> 15, gain, shift);
}

static __attribute__((noinline)) int32_t br_env_render_synth(
    br_env_t *e, const br_sound_t *s, int32_t *row, uint32_t n, uint32_t calibration_q6)
{
    uint32_t level = s->mute ? 0u : br_bound(s->level, 127u);
    uint32_t gain = e->velocity * level;
    uint32_t gain_q15 = (gain * 32768u + 8064u) / 16129u;
    uint32_t shift = 0u;
    if (calibration_q6 != 64u)
        gain_q15 = (gain_q15 * calibration_q6 + 32u) >> 6;
    while (gain_q15 > 32768u) { gain_q15 >>= 1; ++shift; }

    /* Only a block starting in sustain folds the two gains. If decay
     * reaches sustain mid-block, keep the two original rounding steps. */
    uint32_t fold = e->stage == BR_ENV_SUSTAIN;
    int32_t folded = fold ? br_filter_mul_q15((int32_t)e->amp, gain_q15) : 0;
    uint32_t i = e->velocity_gain_ramp_left;
    if (i > n) i = n;
    int32_t sum = i ? br_env_render_velocity_ramp(e, row, i, level, calibration_q6) : 0;

    if (fold && e->stage == BR_ENV_SUSTAIN && !e->lpg_gate_remaining) {
#if defined(__clang__)
#pragma clang loop unroll_count(4)
#endif
        for (; i < n; ++i) {
            int32_t sample = row[i];
            row[i] = br_env_sample_gain(sample, folded, shift);
            sum += sample;
        }
        return sum;
    }
    while (i < n) {
        if (!e->lpg_gate_remaining && !fold) {
            uint32_t pos = e->pos;
            if (e->stage == BR_ENV_ATTACK) {
                uint32_t top = 32767u << 16, step = e->attack_step;
                uint32_t end = i + br_env_before_edge(pos < top ? top - pos : 0u, step, n - i);
                for (; i < end; ++i) {
                    int32_t sample = row[i];
                    pos += step;
                    row[i] = br_env_amp_gain(sample, pos >> 16, gain_q15, shift);
                    sum += sample;
                }
                e->pos = pos;
                if (i == n) { e->amp = pos >> 16; break; }
            } else if (e->stage == BR_ENV_DECAY || e->stage == BR_ENV_RELEASE) {
                uint32_t step = e->stage == BR_ENV_DECAY ? e->decay_step : e->release_step;
                uint32_t target = e->stage == BR_ENV_DECAY ? e->decay_target : 0u;
                uint32_t end = i + br_env_before_edge(pos > target ? pos - target : 0u, step, n - i);
#if defined(__clang__)
#pragma clang loop unroll_count(4)
#endif
                for (; i < end; ++i) {
                    int32_t sample = row[i];
                    pos -= step;
                    row[i] = br_env_amp_gain(sample, br_env_level(pos), gain_q15, shift);
                    sum += sample;
                }
                e->pos = pos;
                if (i == n) { e->amp = br_env_level(pos); break; }
            } else {
                for (; i < n; ++i) {
                    int32_t sample = row[i];
                    row[i] = br_env_amp_gain(sample, e->amp, gain_q15, shift);
                    sum += sample;
                }
                break;
            }
        }
        /* One stage boundary or a sample with a live gate countdown. */
        int32_t sample = row[i];
        br_env_advance(e);
        row[i++] = fold ? br_env_sample_gain(sample, folded, shift)
                        : br_env_amp_gain(sample, e->amp, gain_q15, shift);
        sum += sample;
    }
    return sum;
}

static inline int32_t br_env_lpg_gain(int32_t x, uint32_t amp, uint32_t gain, int32_t *state)
{
    int32_t raw = br_lpg_sample(x, amp, state);
    int32_t sample = (raw * (int32_t)amp) >> 15;
    return (int32_t)((uint32_t)sample * gain) / 16129;
}

/* Keep the one-pole filter running through release and off. Stop each
 * span just before a stage transition or a timed gate, whichever comes
 * first. br_env_advance handles that sample in the original order. */
static inline __attribute__((always_inline)) int32_t br_env_render_lpg(
    br_env_t *e, const br_sound_t *s, int32_t *row, uint32_t n, uint32_t calibration_q6,
    int32_t *state)
{
    uint32_t level = s->mute ? 0u : br_bound(s->level, 127u);
    uint32_t steady = br_env_level_gain(e->velocity, level, calibration_q6);
    uint32_t full = br_env_level_gain(127u, level, calibration_q6);
    int32_t sum = 0, lpg = *state;
    uint32_t i = 0u;
    while (i < n) {
        if (!e->velocity_gain_ramp_left) {
            uint32_t pos = e->pos, end = n;
            uint32_t gate = e->stage == BR_ENV_RELEASE || e->stage == BR_ENV_OFF ?
                0u : e->lpg_gate_remaining;
            if (gate && gate <= n - i) end = i + gate - 1u;
            uint32_t start = i;
            uint32_t amp = e->amp;
            uint32_t step = 0u;
            if (e->stage == BR_ENV_ATTACK) {
                uint32_t top = 32767u << 16;
                step = e->attack_step;
                end = i + br_env_before_edge(pos < top ? top - pos : 0u, step, end - i);
            } else if (e->stage == BR_ENV_DECAY || e->stage == BR_ENV_RELEASE) {
                uint32_t target = e->stage == BR_ENV_DECAY ? e->decay_target : 0u;
                step = e->stage == BR_ENV_DECAY ? e->decay_step : e->release_step;
                end = i + br_env_before_edge(pos > target ? pos - target : 0u, step, end - i);
                step = 0u - step;
            }
            for (; i < end; ++i) {
                int32_t sample = row[i];
                pos += step;
                if (step) amp = e->stage == BR_ENV_ATTACK ? pos >> 16 : br_env_level(pos);
                row[i] = br_env_lpg_gain(sample, amp, steady, &lpg);
                sum += sample;
            }
            if (gate) e->lpg_gate_remaining -= i - start;
            e->pos = pos;
            e->amp = amp;
            if (i == n) break;
        }
        uint32_t gain = steady;
        if (e->velocity_gain_ramp_left)
            gain = (br_env_advance_velocity_gain(e) * full + 16384u) >> 15;
        int32_t sample = row[i];
        br_env_advance(e);
        row[i++] = br_env_lpg_gain(sample, e->amp, gain, &lpg);
        sum += sample;
    }
    *state = lpg;
    return sum;
}

BR_POLY_COLD static int32_t br_engine_post_part_row(uint32_t p, int32_t *row,
                                       int32_t *key, uint32_t n)
{
    uint32_t i;
    int32_t osc_sum = 0, part_sum = 0;
    br_sound_t *s = &br_effective_sound[p];
    br_env_t *e = &br_env[p];
    if (br_mode[p] == 0u
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        || br_mode[p] == 3u
#endif
    ) {
        if (e->stage != BR_ENV_OFF) {
            uint32_t calibration_q6 = br_audio_preset_gain(s->preset);
            br_env_refresh(e, s, 1u);
            if (s->amp_mode && p < BR_SYNTH_PARTS) {
                osc_sum = br_env_render_lpg(e, s, row, n, calibration_q6, &br_mono_lpg[p]);
            } else {
                osc_sum = br_env_render_synth(e, s, row, n, calibration_q6);
            }
        }
    } if (br_mode[p] == 4u) {
        if (e->stage != BR_ENV_OFF) {
            br_env_refresh(e, s, 0u);
            uint32_t step = br_env_fall_step(e, n);
            if (e->stage == BR_ENV_SUSTAIN && !e->lpg_gate_remaining) {
                uint32_t amp = e->amp;
                if (amp == 32767u) {
#if defined(__clang__)
#pragma clang loop unroll_count(2)
#endif
                    for (i = 0; i < n; ++i) {
                        row[i] = br_kit_full_gain(row[i]);
                        key[i] = br_kit_full_gain(key[i]);
                    }
                } else for (i = 0; i < n; ++i) {
                    row[i] = br_kit_sample_gain(row[i], amp);
                    key[i] = br_kit_key_gain(key[i], amp);
                }
            } else if (step && n) {
                /* Use the same envelope sample on the kit and its detector. */
                uint32_t pos = e->pos;
                for (i = 0; i < n; ++i) {
                    pos -= step;
                    uint32_t amp = br_env_level(pos);
                    row[i] = br_kit_sample_gain(row[i], amp);
                    key[i] = br_kit_key_gain(key[i], amp);
                }
                e->pos = pos;
                e->amp = br_env_level(pos);
            } else for (i = 0; i < n; ++i) {
                br_env_advance(e);
                row[i] = br_kit_sample_gain(row[i], e->amp);
                key[i] = br_kit_key_gain(key[i], e->amp);
            }
        } else {
            br_source_clear(row, n);
            br_source_clear(key, n);
        }
    }
#if BR_CHORD_VOICE
    if (br_chord_work[p]) br_chord_voice_mix(p, row, n);
#endif
    br_level_apply(p, row, (br_mode[p] == 4u) ? key : 0, n);
    BR_TRACE_STAMP(BR_TS_FILT0 + p);
    if (!s->filter_resonance && !s->filter_keytrack) {
        br_filter[p].band = 0;
#if BR_ENABLE_PLAITS
        /* The merged kit is clipped to 16 bits, has no chord voices and
         * both envelope and level can only attenuate it. At neutral with
         * the fade complete, the wider filter clamp is an identity. Keep
         * the last dry sample for the next low-pass restart. */
        if (br_mode[p] == 4u && (s->filter == 63u || s->filter == 64u) && !br_filter[p].mix) {
            if (n) br_filter[p].low = row[n - 1u];
        } else
#endif
        br_filter_block(&br_filter[p], row, n,
            BR_FILTER_FINE(br_bound(s->filter, 127u), br_mod_state[p].fine[BR_FINE_FILTER]), 0u);
    } else {
        br_filter_block_controls(&br_filter[p], row, n,
            BR_FILTER_FINE(br_bound(s->filter, 127u), br_mod_state[p].fine[BR_FINE_FILTER]),
            br_bound(s->filter_resonance, 127u),
            s->filter_keytrack, e->note);
    }
    BR_TRACE_STAMP(BR_TS_FILT1 + p);
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
    if (br_mode[p] == 4u && br_plaits_kit_pair_quiet(p)) {
        e->stage = BR_ENV_OFF;
        e->amp = 0u;
    }
#endif
    if (n && br_mode[p] != 0u
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        && br_mode[p] != 3u
#endif
    ) {
        /* Pitched modes return the pre-filter oscillator sum instead, so no
         * post-filter read/reduction is needed for those rows. */
#if defined(__clang__)
#pragma clang loop unroll_count(8)
#endif
        for (i = 0; i < n; ++i) part_sum += row[i];
        osc_sum = part_sum;
    }
    br_quiet_part[p] = (br_mode[p] == 0u ? e->stage == BR_ENV_OFF :
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        br_mode[p] == 4u ? br_plaits_kit_pair_quiet(p) && e->stage == BR_ENV_OFF :
#endif
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
        e->stage == BR_ENV_OFF && plaits_quiet(br_dsp[p].plaits)) &&
#else
        0) &&
#endif
        br_filter_quiet(&br_filter[p]);
    if (n == 128u) return br_filter_div_pow2(osc_sum, 7u);
    if (n == 64u) return br_filter_div_pow2(osc_sum, 6u);
    if (n == 32u) return br_filter_div_pow2(osc_sum, 5u);
    return n ? osc_sum / (int32_t)n : 0;
}

static int32_t br_engine_post_part(uint32_t p,
                                   int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    return br_engine_post_part_row(p, bus[p], br_comp_key_row(p), n);
}

#ifdef BR_SPLIT_AUDIO
/* Split a synth track when its effects took more than BR_AUDIO_SPLIT_ON_TICKS
 * in the last block, and fuse it again below BR_AUDIO_SPLIT_OFF_TICKS, so the
 * choice (and the cost history behind it) does not flap. */
#ifndef BR_AUDIO_SPLIT_ON_TICKS
/* On the FM-1, hand FX to the next available core above 64 us
 * at 24 ticks/us. Keep hysteresis when a send is ramping. */
#define BR_AUDIO_SPLIT_ON_TICKS (BR_AUDIO_FM1_SCHEDULER ? 1536u : 3000u)
#endif
#ifndef BR_AUDIO_SPLIT_OFF_TICKS
#define BR_AUDIO_SPLIT_OFF_TICKS (BR_AUDIO_FM1_SCHEDULER ? 1024u : 2000u)
#endif
static uint8_t br_audio_split_state[BR_SYNTH_PARTS];
/* Diagnostic 0x9b: halves built as a split graph, and split tracks summed over them. */
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
uint32_t br_audio_split_blocks, br_audio_split_tracks;
#endif
#if defined(BR_SOURCE_QUEUE_TEST)
uint32_t br_audio_split_test_force; /* bit p forces track p split in host tests */
#endif
static uint32_t br_audio_split_track(uint32_t p, uint32_t n)
{
    uint32_t cost;
    if (p >= BR_SYNTH_PARTS || n != BR_BLOCK || !br_audio_source_fx_fusion_active ||
        br_pipeline_enabled) return 0u;
#if defined(BR_SOURCE_QUEUE_TEST)
    if ((br_audio_split_test_force >> p) & 1u) return 1u;
#endif
    cost = br_audio_call_fx_fusion_cost(p);
    if (br_audio_split_state[p]) {
        if (cost < BR_AUDIO_SPLIT_OFF_TICKS) br_audio_split_state[p] = 0u;
    } else if (cost > BR_AUDIO_SPLIT_ON_TICKS && cost != UINT32_MAX) {
        br_audio_split_state[p] = 1u;
    }
    return br_audio_split_state[p];
}

#if BR_CONTROL_RAM
__attribute__((minsize))
#endif
static BR_CONTROL_CODE uint32_t br_audio_build_fusion_jobs(
    int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    uint32_t p, i, count = 0u, split = 0u;
    for (p = 0u; p < BR_PARTS; ++p) {
        if (br_mode[p] == 4u) {
            uint32_t finish, lane_jobs[BR_AUDIO_KIT_JOB_LANES];
            uint32_t lane, lane_count = BR_AUDIO_KIT_JOB_LANES;
#if !BR_AUDIO_FUSION_FOUR_WAY_KIT
            lane_count = 2u;
#endif
#if BR_CONTROL_RAM
#pragma clang loop unroll(disable)
#endif
            for (lane = 0u; lane < lane_count; ++lane) {
                uint32_t job = count++;
                uint32_t lane_mask;
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
                lane_mask = 1u << lane;
#else
                lane_mask = lane ? BR_KIT_LANES_B : BR_KIT_LANES_A;
#endif
                lane_jobs[lane] = job;
                br_audio_source_jobs[job].part = p;
                br_audio_source_jobs[job].frames = n;
                br_audio_source_jobs[job].output = br_audio_kit_partial[0][lane];
                br_audio_source_jobs[job].lane_mask = lane_mask;
                br_audio_source_jobs[job].key = br_audio_kit_key_output(
                    p, lane, lane_mask);
                br_audio_source_jobs[job].predecessor = UINT32_MAX;
                br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
                br_audio_source_jobs[job].kind = BR_AUDIO_JOB_SOURCE;
            }

            finish = count++;
            br_audio_source_jobs[finish].part = p;
            br_audio_source_jobs[finish].frames = n;
            br_audio_source_jobs[finish].output = bus[p];
            br_audio_source_jobs[finish].lane_mask = BR_DRUM_ALL_MASK;
            br_audio_source_jobs[finish].key = 0;
            br_audio_source_jobs[finish].predecessor = lane_jobs[0];
            br_audio_source_jobs[finish].predecessor2 = lane_jobs[1];
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            br_audio_source_jobs[finish].predecessor3 = lane_jobs[2];
            br_audio_source_jobs[finish].predecessor4 = lane_jobs[3];
#else
            br_audio_source_jobs[finish].predecessor3 = UINT32_MAX;
            br_audio_source_jobs[finish].predecessor4 = UINT32_MAX;
#endif
            br_audio_source_jobs[finish].kind = BR_AUDIO_JOB_KIT_FINALIZE;
        } else {
            uint32_t job = count++;
            br_audio_source_jobs[job].part = p;
            br_audio_source_jobs[job].frames = n;
            br_audio_source_jobs[job].output = bus[p];
            br_audio_source_jobs[job].lane_mask = BR_DRUM_ALL_MASK;
            br_audio_source_jobs[job].key = 0;
            br_audio_source_jobs[job].predecessor = UINT32_MAX;
            br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
            br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
            br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
            br_audio_source_jobs[job].kind = BR_AUDIO_JOB_FUSED_TRACK;
            if (job == p && br_audio_split_track(p, n)) {
                br_audio_source_jobs[job].kind = BR_AUDIO_JOB_TRACK_SOURCE;
                split |= 1u << p;
            }
        }
    }
    /* Only the standard graph (three synth tracks at 0..2, the four-lane kit at
     * 3..7) gains an effects tail; anything else stays fused. */
    const uint32_t standard = BR_AUDIO_FUSION_FOUR_WAY_KIT && count == 8u &&
        br_mode[BR_DRUM_PART] == 4u;
    if (split && !standard) {
        for (p = 0u; p < BR_SYNTH_PARTS; ++p)
            if ((split >> p) & 1u) br_audio_source_jobs[p].kind = BR_AUDIO_JOB_FUSED_TRACK;
        split = 0u;
    }
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    if (split) {
        ++br_audio_split_blocks;
        br_audio_split_tracks += (uint32_t)__builtin_popcount(split);
    }
#endif
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) {
        uint32_t job;
        if (!((split >> p) & 1u)) continue;
        job = count++;
        br_audio_source_jobs[job].part = p;
        br_audio_source_jobs[job].frames = n;
        br_audio_source_jobs[job].output = bus[p];
        br_audio_source_jobs[job].lane_mask = BR_DRUM_ALL_MASK;
        br_audio_source_jobs[job].key = 0;
        br_audio_source_jobs[job].predecessor = p;
        br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
        br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
        br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
        br_audio_source_jobs[job].kind = BR_AUDIO_JOB_TRACK_FX;
    }
    /* Both returns consume the previous block's sends. If track 3 times
     * them as its own FX, it can cross SPLIT_ON, then fall below SPLIT_OFF
     * as soon as the returns move out. Give them a stable job of their own
     * on full standard blocks, independent of the three track thresholds. */
    if (standard && n == BR_BLOCK && br_audio_source_fx_fusion_active &&
        !br_pipeline_enabled && br_audio_shared_fx_runs()) {
        uint32_t job = count++;
        br_audio_source_jobs[job].part = BR_DRUM_PART - 1u;    /* the reverb's host track */
        br_audio_source_jobs[job].frames = n;
        br_audio_source_jobs[job].output = bus[BR_DRUM_PART - 1u];
        br_audio_source_jobs[job].lane_mask = BR_DRUM_ALL_MASK;
        br_audio_source_jobs[job].key = 0;
        br_audio_source_jobs[job].predecessor = UINT32_MAX;
        br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
        br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
        br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
        br_audio_source_jobs[job].kind = BR_AUDIO_JOB_SHARED_REVERB;
        br_audio_call_fx_shared_reverb_separate();
#if defined(BR_FX_GLOBAL_DELAY) && BR_FX_GLOBAL_DELAY
        br_audio_call_fx_shared_delay_separate();
#endif
    }
    for (i = 0u; i < count; ++i) br_audio_source_jobs[i].state = 0u;
    return count;
}
#endif

/* Arpeggiator. The main loop publishes each synth track's held keys in
 * br_arp_keys (a seqlock: odd while it writes) and the settings in br_part.
 * This runs on CPU0 once per block, before the sequencer, and plays the
 * track's own voice. Like sequencer steps, arp notes are block-quantised.
 * While the transport runs, steps sit on the beat grid so recorded notes
 * line up; while stopped, the arp free-runs from the first key. */
typedef struct {
    uint8_t notes[BR_ARP_MAX_NOTES], count;    /* last consistent key snapshot */
    uint8_t sounding, step_note, repeats_left, last_count, was_playing; /* sounding: note + 1, 0 = none */
    uint32_t order_pos, gate_left, sub_left, sub_frames, free_left, step_count, rng;
} br_arp_state_t;
static br_arp_state_t br_arp_state[BR_SYNTH_PARTS];
static const uint8_t br_arp_divisor[BR_ARP_RATES] = {2u, 3u, 4u, 6u, 8u};

/* Tell the main loop about an arp note while the transport runs, with the
 * sequencer position at this block's start, so REC can write it. */
BR_COLD_SIZE static void br_arp_record(uint32_t p, uint32_t note, uint32_t on)
{
    uint32_t w = br_arp_rec_write;
    volatile br_arp_rec_t *e;
    if (!br_playing || w - br_arp_rec_read >= BR_ARP_REC_SLOTS) return;
    e = &br_arp_rec[w % BR_ARP_REC_SLOTS];
    e->part = (uint8_t)p; e->note = (uint8_t)note; e->on = (uint8_t)on;
    e->clock = br_seq_clock[p];
    e->step = br_step_pos[p];
    e->duration = br_seq_current_duration[p];
    e->elapsed = br_seq_current_duration[p] - br_seq_frames[p];
    e->unit = br_seq_micro_unit[p];
    RING_PUBLISH();
    br_arp_rec_write = w + 1u;
}

BR_COLD_SIZE static void br_arp_stop_note(uint32_t p, br_arp_state_t *a)
{
    if (!a->sounding) return;
    br_release_note(p, a->sounding - 1u);
    br_midi_out_note_off(BR_MIDI_OUT_ARP, p);
    br_arp_record(p, a->sounding - 1u, 0u);
    a->sounding = 0u;
    a->gate_left = 0u;
}

/* Each track's LFOs modulate the live arp settings without altering their
 * stored values. Full depth spans the destination's complete range. */
BR_POLY_COLD static uint32_t br_arp_modulated(uint32_t p, uint32_t target,
                                               uint32_t base, uint32_t low, uint32_t high)
{
    int32_t amount = 0;
    for (uint32_t i = 0; i < BR_LFOS; ++i) {
        const br_lfo_config_t *l = &br_cached_mod[p].lfo[i];
        if (l->target == target && l->depth) {
            uint32_t wave = l->wave < BR_WAVE_COUNT ? l->wave : BR_WAVE_SINE;
            amount += br_mod_lfo(&br_mod_state[p], i, wave) * (int32_t)br_mod_clamp_u7(l->depth) / 127;
        }
    }
    {
        int32_t lfo[BR_LFOS];
        br_mod_state[p].global_lfo = br_global_lfo_signal();
        br_mod_state[p].song[0] = br_song_value[0]; br_mod_state[p].song[1] = br_song_value[1];
        for (uint32_t i = 0; i < BR_LFOS; ++i) {
            uint32_t wave = br_cached_mod[p].lfo[i].wave;
            lfo[i] = br_mod_lfo(&br_mod_state[p], i, wave < BR_WAVE_COUNT ? wave : BR_WAVE_SINE);
        }
        for (uint32_t i = 0; i < BR_EFFECTIVE_ROUTES; ++i) {
            const br_route_config_t *r = &br_cached_mod[p].route[i];
            if (r->enabled && r->target == target && br_mod_source_active(r->source))
                amount += br_mod_source(&br_mod_state[p], r->source, (int32_t)br_env[p].amp, lfo) *
                          br_mod_clamp_i7(r->amount) / 127;
        }
    }
    if (amount > 32767) amount = 32767;
    if (amount < -32767) amount = -32767;
    int32_t delta = amount * (int32_t)(high - low);
    delta = delta < 0 ? -((-delta + 16383) / 32767) : (delta + 16383) / 32767;
    int32_t value = (int32_t)base + delta;
    return (uint32_t)(value < (int32_t)low ? low : value > (int32_t)high ? high : value);
}

/* Start note at this block's start. A gate shorter than the block still
 * sounds for one block, like a short sequencer gate. */
BR_COLD_SIZE static void br_arp_play(uint32_t p, br_arp_state_t *a, uint32_t note,
                        uint32_t frames, uint32_t n)
{
    uint32_t gate = br_arp_modulated(p, BR_TARGET_ARP_GATE, br_part[p].arp_gate, 1u, 127u), length;
    br_arp_stop_note(p, a);
    br_start_note(p, note, 100u, 0u);
    br_midi_out_note_on(BR_MIDI_OUT_ARP, p, note, 100u);
    br_arp_record(p, note, 1u);
    a->sounding = (uint8_t)(note + 1u);
    length = gate >= 127u ? frames : frames * (gate + 1u) / 128u;
    a->gate_left = length > n ? length - n : 1u;
}

/* The next note for the current mode, keys and octave range. */
BR_COLD_SIZE static uint32_t br_arp_next_note(uint32_t p, br_arp_state_t *a, uint32_t octaves)
{
    uint8_t sorted[BR_ARP_MAX_NOTES];
    uint32_t mode = br_arp_modulated(p, BR_TARGET_ARP_MODE, br_part[p].arp_mode, 0u, BR_ARP_MODES - 1u);
    uint32_t count = a->count, length = count * octaves, i, j, index;
    uint32_t pos = a->order_pos++;
    for (i = 0u; i < count; ++i) sorted[i] = a->notes[i];
    if (mode != BR_ARP_AS_PLAYED)
        for (i = 1u; i < count; ++i)
            for (j = i; j && sorted[j - 1u] > sorted[j]; --j) {
                uint8_t t = sorted[j]; sorted[j] = sorted[j - 1u]; sorted[j - 1u] = t;
            }
    if (mode == BR_ARP_RANDOM) {
        a->rng = a->rng * 1664525u + 1013904223u;
        index = (a->rng >> 16) % length;
    } else if (mode == BR_ARP_DOWN) index = length - 1u - pos % length;
    else if (mode == BR_ARP_UP_DOWN && length > 2u) {
        uint32_t cycle = 2u * length - 2u, at = pos % cycle;
        index = at < length ? at : cycle - at;
    } else index = pos % length;
    i = sorted[index % count] + 12u * (index / count);
    return i > 127u ? 127u : i;
}

BR_POLY_COLD static void br_arp_step(uint32_t p, br_arp_state_t *a, uint32_t step_frames, uint32_t n)
{
    uint32_t octaves = br_arp_modulated(p, BR_TARGET_ARP_OCTAVES, br_part[p].arp_octaves, 1u, BR_ARP_MAX_OCTAVES), repeats = 1u;
    if (octaves < 1u) octaves = 1u;
    if (octaves > BR_ARP_MAX_OCTAVES) octaves = BR_ARP_MAX_OCTAVES;
    if (repeats < 1u) repeats = 1u;
    if (repeats > BR_ARP_MAX_REPEAT) repeats = BR_ARP_MAX_REPEAT;
    a->step_note = (uint8_t)br_arp_next_note(p, a, octaves);
    a->sub_frames = step_frames / repeats;
    if (!a->sub_frames) a->sub_frames = 1u;
    a->repeats_left = (uint8_t)(repeats - 1u);
    a->sub_left = a->sub_frames > n ? a->sub_frames - n : 1u;
    br_arp_play(p, a, a->step_note, a->sub_frames, n);
    ++a->step_count;
}

BR_POLY_COLD static void br_arp_process(uint32_t p, uint32_t n)
{
    br_arp_state_t *a = &br_arp_state[p];
    const volatile br_arp_keys_t *keys = &br_arp_keys[p];
    uint32_t seq, i, rate, step, swing, quarter;
    /* Arp off and nothing left to wind down: skip the key snapshot entirely. */
    if (!br_arp_on && !a->sounding && !a->count && !a->last_count && !a->repeats_left) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        br_clock_experiment.arp_start_armed[p] = 0u;
#endif
        return;
    }
    seq = keys->seq;
    if (!(seq & 1u)) {
        uint32_t count = keys->count;
        uint8_t copy[BR_ARP_MAX_NOTES];
        if (count > BR_ARP_MAX_NOTES) count = BR_ARP_MAX_NOTES;
        for (i = 0u; i < count; ++i) copy[i] = keys->notes[i];
        RING_PUBLISH();
        if (keys->seq == seq) {
            for (i = 0u; i < count; ++i) a->notes[i] = copy[i];
            a->count = (uint8_t)count;
        }
    }
    if (!br_arp_on || !a->count) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        br_clock_experiment.arp_ready[p] = 0u;
        br_clock_experiment.arp_start_armed[p] = 0u;
#endif
        br_arp_stop_note(p, a);
        a->repeats_left = 0u;
        a->last_count = 0u;
        a->order_pos = a->step_count = 0u;
        return;
    }
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    /* External-clock Stop/loss must not turn the ARP into a free-running
     * source while the transport is waiting for a clock or Continue. */
    if (br_midi_clock_enabled && !br_playing) {
        br_arp_stop_note(p, a);
        br_clock_experiment.arp_ready[p] = 0u;
        a->repeats_left = 0u;
        a->was_playing = 0u;
        a->last_count = a->count;
        return;
    }
#endif
    rate = br_arp_modulated(p, BR_TARGET_ARP_RATE, br_part[p].arp_rate, 0u, BR_ARP_RATES - 1u);
    quarter = br_tempo_quarter_frames();
    step = quarter / br_arp_divisor[rate];
    if (!step) step = 1u;
    /* Swing follows the project setting on straight rates only. */
    swing = br_arp_divisor[rate] % 3u ?
        br_bound(br_swing, BR_SWING_MAX) : 0u;
    /* Notes started in earlier blocks: gate, then any repeat. */
    if (a->sounding && a->gate_left) {
        if (a->gate_left <= n) br_arp_stop_note(p, a);
        else a->gate_left -= n;
    }
    if (a->repeats_left) {
        if (a->sub_left <= n) {
            --a->repeats_left;
            br_arp_play(p, a, a->step_note, a->sub_frames, n);
            a->sub_left += a->sub_frames;
        }
        a->sub_left -= a->sub_left > n ? n : a->sub_left;
    }
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.enabled && br_playing && br_clock_experiment.period_q16) {
        fm1_mca_t *grid = &br_clock_experiment.arp[p];
        uint64_t start = br_clock_experiment.arp_start_armed[p] ?
            br_clock_experiment.arp_start_phase_q16 : br_clock_experiment.phase_q16;
        uint64_t end = br_clock_experiment.phase_end_q16;
        br_clock_experiment.arp_start_armed[p] = 0u;
        uint32_t d = br_arp_divisor[rate], length = 0u;
        uint32_t grid_swing = d % 3u ? swing : 0u;
        if (!br_clock_experiment.arp_ready[p] || br_clock_experiment.gap_block ||
            grid->divisor != d || grid->swing != grid_swing) {   /* after a half nobody heard: restart here */
            if (!fm1_mca_start(grid, start, d, swing)) br_clock_experiment.invalid = 1u;
            br_clock_experiment.arp_ready[p] = 1u;
        }
        int hit = fm1_mca_advance(grid, end, br_clock_experiment.period_q16, &length);
        if (hit < 0) { br_clock_experiment.invalid = 1u; br_playing = 0u; }
        else if (hit) br_arp_step(p, a, length, n);
    } else
#endif
    if (br_playing) {
        /* Beat-grid position of this block within the 4/4 bar. */
        uint32_t bar = 4u * quarter, k, hit = 0u, length = step;
        uint32_t end = (br_global_beat & 3u) * quarter + br_metro_frames;
        uint32_t start = end >= n ? end - n : end + bar - n;
        if (start > end) end += bar;
        uint32_t d = br_arp_divisor[rate];
        /* Boundaries are exact on every beat, so triplets do not drift. */
        k = start * d / quarter;
        for (i = 0u; i < 2u && !hit; ++i, ++k) {
            uint32_t at = (k / d) * quarter + (k % d) * quarter / d +
                ((k & 1u) ? step * swing / 128u : 0u);
            if (at >= start && at < end) {
                hit = 1u;
                if (swing) {
                    uint32_t next = k + 1u;
                    uint32_t next_at = (next / d) * quarter + (next % d) * quarter / d +
                        ((next & 1u) ? step * swing / 128u : 0u);
                    length = next_at - at;
                }
            }
        }
        if (hit) br_arp_step(p, a, length, n);
    } else {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        br_clock_experiment.arp_ready[p] = 0u;
#endif
        /* Free-running: the first key sounds at once. */
        if (!a->last_count || a->was_playing) a->free_left = 0u;
        if (a->free_left <= n) {
            uint32_t length = !swing ? step : (a->step_count & 1u) ?
                step * (128u - swing) / 128u : step * (128u + swing) / 128u;
            br_arp_step(p, a, length, n);
            a->free_left += length;
        }
        a->free_left -= a->free_left > n ? n : a->free_left;
    }
    a->was_playing = (uint8_t)br_playing;
    a->last_count = a->count;
}

BR_COLD_SIZE static void br_arp_reset(void)
{
    uint32_t p;
    memset(br_arp_state, 0, sizeof br_arp_state);
    for (p = 0u; p < BR_SYNTH_PARTS; ++p) br_arp_state[p].rng = 0x2545F491u * (p + 1u);
}

/* Modulation capture/advance and scheduler-history commit prepare the NEXT
 * block; nothing in this block's FX or output reads them. They are recorded
 * here and run once, by CPU1 at the start of the master-FX stream (where it
 * would otherwise wait for CPU0's first mix slice) or by CPU0 afterwards.
 * On the low-pass path CPU0 can advance the global clock before dispatch
 * and finish the rest after publishing the final mix slice. */
enum { BR_POST_PENDING = 1u, BR_POST_CLOCK_ADVANCED = 2u };
static struct {
    int32_t (*bus)[BR_BLOCK];
    int32_t osc[BR_PARTS];
    uint32_t n, history_count;
    volatile uint32_t pending;
    uint32_t history;
} br_post_join;

static void br_engine_post_join_run(void)
{
    uint32_t p, i;
    uint32_t pending = br_post_join.pending;
    if (!pending) return;
    br_post_join.pending = 0u;
#if defined(BR_POST_JOIN_HISTORY_AVAILABLE)
    if (br_post_join.history)
        br_audio_fusion_history_commit(br_post_join.history_count);
#endif
    if (br_post_join.n) {
        int32_t sum = 0, mix;
        for (i = 0; i < br_post_join.n; ++i)
            for (p = 0; p < BR_PARTS; ++p) sum += br_post_join.bus[p][i];
        mix = sum / (int32_t)br_post_join.n;
        if (pending != BR_POST_CLOCK_ADVANCED) BR_CONTROL_CALL(br_global_lfo_advance, br_post_join.n);
        for (p = 0; p < BR_PARTS; ++p) {
            br_mod_capture(&br_mod_state[p], br_post_join.osc[p], mix);
            for (uint32_t j = 0u; j < BR_LFOS; ++j)
                br_mod_state[p].sync_div[j] = br_part_pending[p].lfo_sync[j] ? (uint8_t)((br_part_pending[p].lfo_division[j] & 15u) + 1u) : 0u;
            br_mod_advance(&br_mod_state[p], &br_cached_mod[p], br_post_join.n);
        }
    }
}

BR_AUDIO_API void br_engine_post_join_finish(void)
{
    br_engine_post_join_run();
}

#if BR_IDLE_STAGE_TICKS && defined(FM1_DEVICE)
volatile uint32_t br_idle_stamp[BR_IDLE_STAMPS];
#endif
/* The second br_build_effective pass of a block (after the events, arp and sequencer) is skipped for a part whose
 * inputs are exactly those pass 1 used: br_mod_effective is a pure function of the modulation state, the amp, the
 * cached config/sound/fx (changed only by br_snapshot, pass 1) and the global LFO it reads, and nothing between the
 * passes writes br_effective_sound / br_effective_fx / br_pitch_mod_q7 / br_level_raw. Parts with modulation
 * inactive already return at once from br_build_effective. Off for wheels (SMK-37: the foreground moves them) and
 * with the polyphony scheduler (its own amp). BR_IDLE_SKIP_BUILD_PASS2=0 restores the second pass. */
#ifndef BR_IDLE_SKIP_BUILD_PASS2
#define BR_IDLE_SKIP_BUILD_PASS2 1
#endif
typedef struct {
    br_mod_state_t state;
    int32_t amp;
    uint32_t wave, glfo_phase;
    int32_t glfo_held;
    uint32_t valid;
} br_pass1_key_t;
static br_pass1_key_t br_pass1_key[BR_PARTS];
static void br_pass1_key_make(br_pass1_key_t *k, uint32_t p)
{
    k->state = br_mod_state[p];
    k->amp = (int32_t)br_env[p].amp;
    k->wave = br_master.global_lfo.wave;
    k->glfo_phase = br_global_lfo_state.phase[0];
    k->glfo_held = br_global_lfo_state.held[0];
    k->valid = 1u;
}
static inline uint32_t br_pass2_skippable(uint32_t p)
{
#if BR_CAP_WHEELS && defined(FM1_DEVICE)
    (void)p; return 0u;
#else
    const br_pass1_key_t *key = &br_pass1_key[p];
    if (!BR_IDLE_SKIP_BUILD_PASS2 || br_cached_mod_inactive[p] || !key->valid) return 0u;
    /* Compare the live state directly instead of copying it to a second key. */
    return key->amp == (int32_t)br_env[p].amp &&
        key->wave == br_master.global_lfo.wave &&
        key->glfo_phase == br_global_lfo_state.phase[0] &&
        key->glfo_held == br_global_lfo_state.held[0] &&
        br_audio_snapshot_equal(&key->state, &br_mod_state[p], sizeof key->state);
#endif
}

/* Only the dual-core fusion graph owns both send buffers
 * throughout the render. The host fixture supplies the same worker API. */
#if (defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO) && \
     defined(BR_SPLIT_AUDIO) && BR_AUDIO_FUSION_ONLY_BUILD && BR_FX_GLOBAL_DELAY && \
     defined(FM1_DEVELOPMENT_DIAGNOSTICS) && !FM1_DEVELOPMENT_DIAGNOSTICS) || defined(BR_EARLY_REVERB_TEST)
#define BR_EARLY_REVERB 1
static void br_gr_start_early(void);
static uint32_t br_gr_wait_early(void);
#else
#define BR_EARLY_REVERB 0
#endif

BR_POLY_COLD BR_AUDIO_API void br_engine_render(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n)
{
    uint32_t p, i;
    BR_IDLE_STAMP(1);
    BR_IDLE_CLEAR_ACC();
    int32_t osc_block[BR_PARTS] = {0, 0, 0, 0};
#ifdef BR_SPLIT_AUDIO
    /* PI32 loads the aggregate initializer from flash on each render.
     * Field stores keep the invalid index and both timestamps immediate. */
    br_audio_source_late_t late_job;
    late_job.index = UINT32_MAX;
    late_job.returned_tick = late_job.cutoff_tick = 0u;
    uint32_t late_accepted = 0u, late_deadline = 0u, late_sequence = 0u;
    uint32_t late_executor = 0u;
    uint32_t complete_watch = 0u;
    br_audio_late_render = 0u;
    br_audio_source_publication_enabled = 0u;
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG && defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    uint32_t failure_queue_origin_tick = 0u;
    uint32_t failure_queue_origin_estimated = 0u;
    uint32_t failure_queue_source_start_tick = 0u;
    uint32_t failure_queue_source_start_valid = 0u;
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED && defined(BR_SPLIT_AUDIO)
    uint32_t runtime_trace_chunk = 0u;
#endif
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    fm1_audio_cpu1_join_clear();
#endif
    br_audio_source_fx_fusion_active = 0u;
#ifdef BR_SPLIT_AUDIO
    uint32_t source_job_count = 0u;
#endif
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    uint32_t source_wall_start;
#endif
#if defined(FM1_DEVICE) || defined(BR_DIAGNOSTIC_TEST)
    for (p = 0; p < BR_PARTS; ++p) {
        for (i = 0u; i < BR_AUDIO_DIAGNOSTIC_SOURCE_SLOTS; ++i)
            br_diagnostic_part_synth_ticks[p][i] = 0u;
    }
#endif
    if (n > BR_BLOCK) n = BR_BLOCK;
    for (p = 0u; p < BR_PARTS; ++p) br_seq_clock[p] += n;
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    /* A contained C1 (held in reset) leaves CPU0 to render alone. */
    if (fm1_cpu1_worker_fault && !fm1_cpu1_worker_contained()) br_audio_source_worker_fault = 1u;
#endif
    /* The kit finalizer (or non-fused merge) overwrites the entire detector
     * row before any reader runs. Keep the reference clear for comparisons. */
    if (!BR_IDLE_SKIP_COMP_KEY_CLEAR)
        memset(br_comp_key, 0, sizeof br_comp_key);
    BR_IDLE_STAMP(2);
#if defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (br_audio_source_worker_fault) {
        for (p = 0; p < BR_PARTS; ++p)
            for (i = 0; i < n; ++i) bus[p][i] = 0;
        return;
    }
#endif
    if (!br_ready) {
        for (p = 0; p < BR_PARTS; ++p)
            for (i = 0; i < n; ++i) bus[p][i] = 0;
        return;
    }
#if BR_EARLY_REVERB
    if (bus && n == BR_BLOCK && br_audio_source_fx_fusion && !br_pipeline_enabled)
        br_gr_start_early();
#endif
    for (p = 0; p < BR_PARTS; ++p) {
        /* Keep both cold paths out of the usual block. An odd revision
         * still needs the snapshot retry. Successful snapshots validate
         * the preset before publication, including a song latch between
         * these two passes. Modulation only changes the effective sound. */
        uint32_t revision = br_part[p].revision;
        if ((revision & 1u) || revision != br_cached_revision[p]) br_snapshot(p);
        if (br_cached_sound[p].preset != br_active_preset[p]) br_select_mode(p);
        br_build_effective(p);
        br_pass1_key[p].valid = 0u;
#if !(BR_CAP_WHEELS && defined(FM1_DEVICE))
        if (BR_IDLE_SKIP_BUILD_PASS2 && !br_cached_mod_inactive[p]) br_pass1_key_make(&br_pass1_key[p], p);
#endif
    }
    BR_IDLE_STAMP(3);
#if BR_MODEL_MOD || (BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE)
    /* this block's note starts are marked anew: from here on (transport, events, the arpeggiator, the
     * sequencer) until br_model_mono_limit */
    for (p = 0; p < BR_SYNTH_PARTS; ++p) br_model_note[p] = 0u;
#endif
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (!!br_midi_clock_enabled != br_clock_source_prev ||
        br_clock_generation_seen != br_midi_clock_generation) {
        /* A project recall or two toggles between blocks can return to the
         * same source value; generation still invalidates the old epoch. */
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
        br_clock_prev_f8_valid = 0u;
#endif
        if (br_clock_source_prev == !!br_midi_clock_enabled && br_midi_clock_enabled)
            br_clock_experiment.anchor.valid = 0u;
        if (br_playing || br_transport_prev) br_midi_apply_transport(0xFCu);
        br_midi_paused = 0u;
        br_clock_experiment.enabled = 0u;
        br_clock_experiment.invalid = 0u;
        br_clock_experiment.wait_transport = 0u;
        br_clock_experiment.pulse_tracks = 0u;
        br_clock_experiment.song_position = 0u;
        br_midi_clock_active = 0u;
        if (!br_midi_clock_enabled) br_clock_experiment.anchor.valid = 0u;
        br_clock_source_prev = !!br_midi_clock_enabled;
        br_clock_generation_seen = br_midi_clock_generation;
    }
#endif
    br_take_events();
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    br_clock_project();
    if (br_clock_experiment.enabled && br_clock_experiment.period_q16)
        br_clock_span(n);
#endif
    BR_IDLE_STAMP(4);
    /* A stopped selection can take several input passes. The external
     * start already reset the grids on its first F8. Keep that origin. */
    if (br_song_wait != BR_SONG_SELECTING) {
        if (!br_playing && br_transport_prev) {
            for (p = 0; p < BR_PARTS; ++p) br_stop_part(p);
            br_metro_frames = 0u;
            br_transport_phase = 0u;
            br_global_beat = 0u;
        } else if (br_playing && !br_transport_prev) {
            br_transport_reset_position();
        }
        br_transport_prev = br_playing;
    }
    br_midi_out_clock(n);
#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
    br_pattern_irq_normalize_internal();
    br_pattern_irq_check_external_gap();
    /* Look for the bar line first: when it falls inside this block the swap (and the song's block
     * state, and its end) is applied now, before this block's steps. Applied a block later, as it
     * was, the outgoing pattern's first step had already sounded: a double trigger at every pattern
     * change, and a clipped repeat of the last hit when a song ended. */
    if (br_playing) br_pattern_host_end_block(n);
    br_pattern_host_begin_block();
#endif
    if (br_playing) {
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
        if (br_clock_experiment.enabled && br_clock_experiment.period_q16) {
            uint64_t rem, phase_end = br_clock_experiment.phase_end_q16;
            uint64_t beat = fm1_clock_div64(phase_end, 24u << 16, &rem);
            br_global_beat = (uint32_t)beat & 3u;
            br_metro_frames = (uint32_t)((rem * br_clock_experiment.period_q16) >> 32);
            br_transport_phase = ((uint32_t)rem * 128u) / (24u << 16);
        } else
#endif
        {
            uint32_t quarter = br_tempo_quarter_frames();
            if (br_metro_frames + n >= quarter) br_global_beat = (br_global_beat + 1u) & 3u;
            br_metro_frames = (br_metro_frames + n) % quarter;
            br_transport_phase = br_metro_frames * 128u / quarter;
        }
    } else if (!br_midi_paused) {
        br_transport_phase = 0u;
    }
    {
        uint32_t hold = 0u;
#if defined(FM1_PATTERN_AUDIO_IRQ) && FM1_PATTERN_AUDIO_IRQ
        /* A bar line is due and a pattern is queued, but the foreground holds the claim: the swap
         * comes in one of the next blocks. Until then the sequencer waits (at most 16 blocks, under
         * 100 ms), so the outgoing pattern's first step does not sound ahead of the new one. */
        if (br_playing && br_pattern_host_due && br_pattern_host_publication && !br_pattern_host_error &&
            br_pattern_host_publication->request_seq != br_pattern_host_publication->audio_seen &&
            br_pattern_host_wait < 16u) { ++br_pattern_host_wait; hold = 1u; }
        else if (!br_pattern_host_due) br_pattern_host_wait = 0u;
        if (br_song_midi && br_song_wait) hold = 1u;
#endif
        BR_IDLE_STAMP(5);
        for (p = 0; p < BR_SYNTH_PARTS; ++p) br_arp_process(p, n);
        br_seq_follow_tempo();
        if (!hold) for (p = 0; p < BR_PARTS; ++p) br_seq_process(p, n);
        BR_IDLE_STAMP(6);
    }
#if BR_COLD_SYNTH_PAIR && BR_CHORD_VOICE
    br_try_cold_pair();
#endif
    br_midi_out_flush(n);
#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
    if (br_clock_experiment.anchor.valid) br_clock_experiment.render_frame += n;
    br_clock_experiment.gap_block = 0u;
#endif
    for (p = 0; p < BR_PARTS; ++p) {
        if (!br_pass2_skippable(p)) br_build_effective(p);
        if (br_cached_sound[p].preset != br_active_preset[p]) br_select_mode(p);
    }
#if BR_MODEL_MOD
    br_model_mono_limit();
#endif
#if BR_CHORD_VOICE
    br_chord_voice_audit(n);
#endif
    BR_IDLE_STAMP(7);
    BR_CONTROL_CALL(br_smooth_sends);
    /* LEVEL maps to (v/127)^2 first (br_level_law), then the existing 5 ms
     * slew runs on that gain: a common source level for the short fade and the
     * fractional correction before the track filter; unchanged levels remain
     * bit-exact and cost nothing extra per sample. */
    for (p = 0; p < BR_PARTS; ++p) {
        uint32_t target = br_level_law(br_level_raw[p]);
        br_effective_sound[p].level = br_level_prepare(&br_level_slew[p], &br_level_block[p],
                                                       target, n, FS / 200u);
    }
    br_snapshot_source_compressor();
    br_prepare_kit_source_controls();
    BR_IDLE_STAMP(8);
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    source_wall_start = fm1_ticks();
#endif
#ifdef BR_SPLIT_AUDIO
    /* In reverse mode CPU1 starts the previous-frame FX batch before CPU0
     * renders the current source frame. The two frames occupy separate slots. */
    if (br_pipeline_enabled && br_pipeline_mode == 2u)
        br_engine_pipeline_process_pending();
#endif
#ifdef BR_SPLIT_AUDIO
    br_audio_source_fx_fusion_active =
        br_audio_source_fx_fusion && !br_pipeline_enabled && n != 0u;
    if (br_audio_source_fx_fusion_active &&
        !br_audio_call_fx_fusion_prepare(bus, n))
        br_audio_source_fx_fusion_active = 0u;
    BR_IDLE_STAMP(9);
    if (br_audio_source_fx_fusion_active) {
        {
            source_job_count = BR_CONTROL_CALL(br_audio_build_fusion_jobs, bus, n);
            BR_IDLE_STAMP(10);
            br_audio_fusion_cost_hints(source_job_count);
        }
    } else {
    for (p = 0; p < BR_PARTS; ++p) {
        if (br_mode[p] == 4u) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            uint32_t lane;
            for (lane = 0u; lane < BR_DRUM_LANES; ++lane) {
                uint32_t job = source_job_count++;
                br_audio_source_jobs[job].part = p;
                br_audio_source_jobs[job].frames = n;
                br_audio_source_jobs[job].output = br_audio_kit_partial[0][lane];
                br_audio_source_jobs[job].lane_mask = 1u << lane;
                br_audio_source_jobs[job].key = br_audio_kit_key_output(
                    p, lane, 1u << lane);
                br_audio_source_jobs[job].predecessor = UINT32_MAX;
                br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
            }
#else
            uint32_t job_a, job_b;
            if (!br_audio_source_legacy_mode && br_mode[p] == 4u && n == BR_BLOCK) {
                job_a = source_job_count; source_job_count += 2u;
                job_b = source_job_count; source_job_count += 2u;
                br_audio_source_jobs[job_a].part = p;
                br_audio_source_jobs[job_a].frames = BR_BLOCK / 2u;
                br_audio_source_jobs[job_a].output = br_audio_kit_partial[0][0];
                br_audio_source_jobs[job_a].lane_mask = BR_KIT_LANES_A;
                br_audio_source_jobs[job_a].key = br_audio_kit_key_output(
                    p, 0u, BR_KIT_LANES_A);
                br_audio_source_jobs[job_a].predecessor = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor4 = UINT32_MAX;
                br_audio_source_jobs[job_a + 1u] = br_audio_source_jobs[job_a];
                br_audio_source_jobs[job_a + 1u].output += BR_BLOCK / 2u;
                if (br_audio_source_jobs[job_a + 1u].key)
                    br_audio_source_jobs[job_a + 1u].key += BR_BLOCK / 2u;
                br_audio_source_jobs[job_a + 1u].predecessor = job_a;
                br_audio_source_jobs[job_b].part = p;
                br_audio_source_jobs[job_b].frames = BR_BLOCK / 2u;
                br_audio_source_jobs[job_b].output = br_audio_kit_partial[0][1];
                br_audio_source_jobs[job_b].lane_mask = BR_KIT_LANES_B;
                br_audio_source_jobs[job_b].key = br_audio_kit_key_output(
                    p, 1u, BR_KIT_LANES_B);
                br_audio_source_jobs[job_b].predecessor = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor4 = UINT32_MAX;
                br_audio_source_jobs[job_b + 1u] = br_audio_source_jobs[job_b];
                br_audio_source_jobs[job_b + 1u].output += BR_BLOCK / 2u;
                if (br_audio_source_jobs[job_b + 1u].key)
                    br_audio_source_jobs[job_b + 1u].key += BR_BLOCK / 2u;
                br_audio_source_jobs[job_b + 1u].predecessor = job_b;
            } else {
                job_a = source_job_count++;
                job_b = source_job_count++;
                br_audio_source_jobs[job_a].part = p;
                br_audio_source_jobs[job_a].frames = n;
                br_audio_source_jobs[job_a].output = br_audio_kit_partial[0][0];
                br_audio_source_jobs[job_a].lane_mask = BR_KIT_LANES_A;
                br_audio_source_jobs[job_a].key = br_audio_kit_key_output(
                    p, 0u, BR_KIT_LANES_A);
                br_audio_source_jobs[job_a].predecessor = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job_a].predecessor4 = UINT32_MAX;
                br_audio_source_jobs[job_b].part = p;
                br_audio_source_jobs[job_b].frames = n;
                br_audio_source_jobs[job_b].output = br_audio_kit_partial[0][1];
                br_audio_source_jobs[job_b].lane_mask = BR_KIT_LANES_B;
                br_audio_source_jobs[job_b].key = br_audio_kit_key_output(
                    p, 1u, BR_KIT_LANES_B);
                br_audio_source_jobs[job_b].predecessor = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job_b].predecessor4 = UINT32_MAX;
            }
#endif
        } else {
            uint32_t job;
            if (!br_audio_source_legacy_mode && (br_mode[p] == 2u || br_mode[p] == 3u) &&
                n == BR_BLOCK) {
                job = source_job_count; source_job_count += 2u;
                br_audio_source_jobs[job].part = p;
                br_audio_source_jobs[job].frames = BR_BLOCK / 2u;
                br_audio_source_jobs[job].output = bus[p];
                br_audio_source_jobs[job].lane_mask = BR_DRUM_ALL_MASK;
                br_audio_source_jobs[job].key = 0;
                br_audio_source_jobs[job].predecessor = UINT32_MAX;
                br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
                br_audio_source_jobs[job + 1u] = br_audio_source_jobs[job];
                br_audio_source_jobs[job + 1u].output += BR_BLOCK / 2u;
                br_audio_source_jobs[job + 1u].predecessor = job;
            } else {
                job = source_job_count++;
                br_audio_source_jobs[job].part = p;
                br_audio_source_jobs[job].frames = n;
                br_audio_source_jobs[job].output = bus[p];
                br_audio_source_jobs[job].lane_mask = BR_DRUM_ALL_MASK;
                br_audio_source_jobs[job].key = 0;
                br_audio_source_jobs[job].predecessor = UINT32_MAX;
                br_audio_source_jobs[job].predecessor2 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor3 = UINT32_MAX;
                br_audio_source_jobs[job].predecessor4 = UINT32_MAX;
            }
        }
    }
    }
    br_audio_source_queue.count = source_job_count;
    br_audio_source_queue.completed = 0u;
    br_audio_source_queue.lock = 0u;
    br_audio_c1_late_record.valid = 0u;
    br_audio_fixed_plan_disable();
#if defined(FM1_DEVICE) || defined(BR_SOURCE_QUEUE_TEST)
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG && defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (br_pipeline_enabled && br_pipeline_source_deadline_valid) {
        br_audio_source_queue.deadline_tick = br_pipeline_source_deadline_tick;
        failure_queue_origin_tick = br_audio_source_queue.deadline_tick -
                                    BR_AUDIO_SOURCE_DRAIN_TICKS;
        failure_queue_origin_estimated = 1u;
    } else {
        failure_queue_origin_tick = br_audio_source_now();
        br_audio_source_queue.deadline_tick = failure_queue_origin_tick +
                                              BR_AUDIO_SOURCE_DRAIN_TICKS;
    }
#else
    br_audio_source_queue.deadline_tick =
        (br_pipeline_enabled && br_pipeline_source_deadline_valid) ?
        br_pipeline_source_deadline_tick :
        br_audio_source_now() + BR_AUDIO_SOURCE_DRAIN_TICKS;
#endif
#else
    br_audio_source_queue.deadline_tick = 0u;
#endif
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
    br_audio_failure_job_profile.flags = 0u;
#endif
    for (i = 0; i < source_job_count; ++i) {
        br_audio_source_jobs[i].state = 0u;
        br_audio_source_jobs[i].duration_ticks = 0u;
        br_audio_source_jobs[i].executor_core = UINT32_MAX;
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
        br_audio_source_jobs[i].failure_profile_start_tick = 0u;
        br_audio_source_jobs[i].failure_profile_flags = 0u;
#endif
#if BR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG
        br_audio_source_jobs[i].failure_profile_stage_flags = 0u;
        br_audio_source_jobs[i].failure_profile_stage_start_tick = 0u;
        br_audio_source_jobs[i].failure_profile_source_ticks = 0u;
        br_audio_source_jobs[i].failure_profile_merge_ticks = 0u;
        br_audio_source_jobs[i].failure_profile_post_ticks = 0u;
        br_audio_source_jobs[i].failure_profile_fx_ticks = 0u;
#endif
        if (!br_audio_source_fx_fusion_active) {
            br_audio_source_jobs[i].affinity_core = UINT32_MAX;
            br_audio_source_jobs[i].predecessor2 = UINT32_MAX;
            br_audio_source_jobs[i].kind = BR_AUDIO_JOB_SOURCE;
            br_audio_source_jobs[i].cost_hint = 0u;
        }
    }
    if (br_audio_source_fx_fusion_active)
        (void)br_audio_fixed_plan_prepare(source_job_count);
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
    if (br_audio_source_fx_fusion_active)
        br_audio_job_timing_begin(n, source_job_count);
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG && defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    if (br_audio_job_timing_collect) {
        failure_queue_source_start_tick = br_audio_job_timing_queue_start;
        failure_queue_source_start_valid = 1u;
    }
#endif
#endif
#if BR_EARLY_REVERB
    /* No source job or delay return may touch the wet rows before this
     * join. On a failed join the worker still owns them until reset. */
    if (!br_gr_wait_early()) {
        br_audio_source_worker_fault = 1u;
        BR_AUDIO_FAULT_SITE(BR_AUDIO_FAULT_SOURCE_JOIN);
        if (br_pipeline_note_worker_reset(fm1_cpu1_worker_abort_hold_reset() == FM1_CPU1_WORKER_OK)) {
            br_audio_source_fusion_cancel();
            for (p = 0; p < BR_PARTS; ++p) {
                for (i = 0; i < n; ++i) bus[p][i] = 0;
                br_stop_part(p);
            }
            memset(br_comp_key, 0, sizeof br_comp_key);
        }
        return;
    }
#endif
    BR_IDLE_STAMP(11);
    br_audio_source_publish();
#if defined(BR_SOURCE_QUEUE_TEST)
    if (br_audio_source_test_parallel && BR_POLY_STANDARD_GRAPH &&
        br_audio_source_can_publish_late(n, source_job_count)) {
        br_audio_source_publication_enabled = 1u;
        br_audio_source_publish();
    }
    br_audio_source_test_reset(source_job_count);
    if (br_audio_source_queue.fixed_plan_active &&
        (!br_audio_source_test_parallel || source_job_count < 2u))
        br_audio_fixed_plan_disable();
    if (br_audio_source_fx_fusion_active && br_audio_source_test_parallel &&
        source_job_count > 1u) {
        uint32_t cpu0_ok, worker_ok;
        if (!br_audio_source_test_start(&br_audio_source_queue)) {
            br_audio_source_worker_fault = 1u;
            br_audio_source_fusion_cancel();
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            return;
        }
#if defined(BR_LATE_COMPLETION_TEST)
        late_deadline = br_audio_source_queue.deadline_tick;
        cpu0_ok = br_audio_source_queue_run_internal(
            br_audio_source_queue_wait_policy(), &late_job);
#else
        cpu0_ok = br_audio_source_queue_run(br_audio_source_queue_wait_policy());
#endif
#if defined(BR_C1_LATE_COMPLETION_TEST)
        { extern void br_audio_source_test_join_boundary(void);
          br_audio_source_test_join_boundary(); }
#endif
#if defined(BR_DIAGNOSTIC_TEST)
        worker_ok = br_audio_source_test_join_ticks(
            br_audio_source_join_timeout_ticks());
#else
        worker_ok = br_audio_source_test_join();
#endif
        if (worker_ok) (void)br_audio_fixed_plan_seal_completed();
#if defined(BR_C1_LATE_COMPLETION_TEST)
        if (br_audio_source_publication_enabled) {
            extern const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void);
            extern uint32_t br_audio_source_test_late_sequence(void);
            const fm1_cpu1_worker_mailbox_t *m = br_audio_source_test_late_mailbox();
            uint32_t completed = 0u, now = br_audio_source_now();
            uint32_t result = m ? m->result : BR_AUDIO_QUEUE_FAILED;
            late_sequence = br_audio_source_test_late_sequence();
            if (worker_ok &&
                       (cpu0_ok == BR_AUDIO_QUEUE_OK ||
                        cpu0_ok == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                        cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                       (!br_audio_source_queue.fixed_plan_active ||
                        (cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                         result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                         (cpu0_ok != BR_AUDIO_QUEUE_OK ||
                          br_audio_source_queue.fixed_plan_cursor[0] ==
                              br_audio_source_queue.fixed_plan_count[0]) &&
                         (result != BR_AUDIO_QUEUE_OK ||
                          br_audio_source_queue.fixed_plan_cursor[1] ==
                              br_audio_source_queue.fixed_plan_count[1]))) &&
                       ((cpu0_ok == BR_AUDIO_QUEUE_OK && result == BR_AUDIO_QUEUE_OK) ||
                        (int32_t)(now - late_deadline) >= 0) &&
                       br_audio_source_joined_graph_valid(
                           bus, n, source_job_count, late_deadline, m,
                           late_sequence, FM1_CPU1_WORKER_OK, result,
                           br_engine_pipeline_uncontained_fault_get() |
                               br_audio_source_worker_fault, &completed)) {
                if (completed < source_job_count) {
                    if (cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                        result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                        (cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED ||
                         result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                        (int32_t)(now - late_deadline) >= 0) {
                        br_audio_source_drop_partial(source_job_count,
                            late_deadline, late_sequence, br_audio_source_now());
                        return;
                    }
                    cpu0_ok = BR_AUDIO_QUEUE_FAILED;
                } else {
                    cpu0_ok = BR_AUDIO_QUEUE_OK;
                    complete_watch = 1u;
                }
            } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
        }
#endif
#if defined(BR_LATE_COMPLETION_TEST)
        if (!br_audio_source_publication_enabled &&
            cpu0_ok == BR_AUDIO_QUEUE_COMPLETE_LATE && worker_ok) {
            extern const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void);
            extern uint32_t br_audio_source_test_late_sequence(void);
            const fm1_cpu1_worker_mailbox_t *m = br_audio_source_test_late_mailbox();
            uint32_t joined_result = m ? m->result : BR_AUDIO_QUEUE_FAILED;
            late_sequence = br_audio_source_test_late_sequence();
            if ((joined_result == BR_AUDIO_QUEUE_OK ||
                 joined_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                br_audio_source_late_join_valid(
                    m, late_sequence,
                    FM1_CPU1_WORKER_OK, joined_result, joined_result,
                    br_engine_pipeline_uncontained_fault_get() |
                        br_audio_source_worker_fault) &&
                (!BR_AUDIO_C1_LATE_OWNER_KNOWN ||
                 br_audio_source_jobs[7].executor_core == 0u) &&
                br_audio_source_accept_complete_late(
                    bus, n, source_job_count, late_deadline, &late_job)) {
                cpu0_ok = BR_AUDIO_QUEUE_OK;
                late_accepted = 1u;
            } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
        }
#endif
#if defined(BR_C1_LATE_COMPLETION_TEST)
        {
            extern const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void);
            const fm1_cpu1_worker_mailbox_t *m = br_audio_source_test_late_mailbox();
            if (!br_audio_source_publication_enabled &&
                (cpu0_ok == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                 cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED ||
                 (m && (m->result == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                        m->result == BR_AUDIO_QUEUE_CUTOFF_DRAINED))) &&
                (!BR_AUDIO_C1_LATE_OWNER_KNOWN || !BR_AUDIO_FUSION_ONLY_BUILD ||
                 !BR_AUDIO_FUSION_FOUR_WAY_KIT || n != BR_BLOCK ||
                 BR_BLOCK != FM1_AUDIO_HALF_FRAMES || source_job_count != 8u ||
                 (cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED && m &&
                  m->result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) ||
                 br_audio_source_queue.fixed_plan_active)) {
                br_audio_source_worker_fault = 1u;
                br_audio_source_fusion_cancel();
                return;
            }
        }
#endif
        if ((cpu0_ok != BR_AUDIO_QUEUE_OK &&
             cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
             cpu0_ok != BR_AUDIO_QUEUE_CUTOFF_DRAINED) || !worker_ok ||
            br_audio_source_queue.completed != br_audio_source_queue.count ||
            !br_audio_source_test_done(source_job_count)) {
            br_audio_source_worker_fault = 1u;
            br_audio_source_fusion_cancel();
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            return;
        }
#if defined(BR_C1_LATE_COMPLETION_TEST) && BR_AUDIO_C1_LATE_OWNER_KNOWN
        if (!br_audio_source_publication_enabled && !late_accepted && BR_AUDIO_FUSION_ONLY_BUILD &&
            BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
            BR_BLOCK == FM1_AUDIO_HALF_FRAMES && source_job_count == 8u) {
            extern const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void);
            extern uint32_t br_audio_source_test_late_sequence(void);
            const fm1_cpu1_worker_mailbox_t *m = br_audio_source_test_late_mailbox();
            late_sequence = br_audio_source_test_late_sequence();
                if (!br_audio_source_complete_watch_valid(bus, n, source_job_count,
                    late_deadline, m, late_sequence,
                    FM1_CPU1_WORKER_OK, m ? m->result : 0u,
                    br_engine_pipeline_uncontained_fault_get() |
                        br_audio_source_worker_fault)) {
                br_audio_source_worker_fault = 1u;
                br_audio_source_fusion_cancel();
                return;
            }
            complete_watch = 1u;
            late_executor = br_audio_source_jobs[7].executor_core;
            cpu0_ok = BR_AUDIO_QUEUE_OK;
        }
#endif
    } else if (br_pipeline_enabled && br_pipeline_mode == 3u) {
        uint32_t cpu0_ok;
        br_engine_pipeline_process_hybrid_pending();
        cpu0_ok = br_audio_source_queue_run(br_audio_source_queue_wait_policy());
        if (!cpu0_ok) {
            br_audio_source_worker_fault = 1u;
            return; /* app_audio() joins ID4 before touching frame/output state. */
        }
    } else if (br_pipeline_enabled && br_pipeline_mode == 2u && br_audio_source_test_parallel) {
        if (!br_audio_source_dispatch_local(1u, 0u, 0u) ||
            br_audio_source_queue.completed != br_audio_source_queue.count ||
            !br_audio_source_test_done(source_job_count)) {
            br_audio_source_worker_fault = 1u;
            return;
        }
    } else if (br_pipeline_enabled && br_audio_source_test_parallel && source_job_count > 1u) {
        uint32_t worker_ok;
        if (!br_audio_source_test_start(&br_audio_source_queue)) {
            br_audio_source_worker_fault = 1u;
            return;
        }
        br_engine_pipeline_process_pending();
#if defined(BR_DIAGNOSTIC_TEST)
        worker_ok = br_audio_source_test_join_ticks(
            br_audio_source_join_timeout_ticks());
#else
        worker_ok = br_audio_source_test_join();
#endif
        if (!worker_ok || br_audio_source_queue.completed != br_audio_source_queue.count ||
            !br_audio_source_test_done(source_job_count)) {
            br_audio_source_worker_fault = 1u;
            return;
        }
    } else if (br_audio_source_legacy_mode && br_audio_source_test_parallel &&
        source_job_count > 1u) {
        uint32_t cpu0_ok, worker_ok;
        br_audio_build_source_batches(source_job_count);
        if (!br_audio_source_test_start(&br_audio_legacy_batches[1])) {
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            return;
        }
        cpu0_ok = br_audio_run_source_batch_cpu0(&br_audio_legacy_batches[0]);
        worker_ok = br_audio_source_test_join();
        if (!cpu0_ok || !worker_ok || !br_audio_source_test_done(source_job_count)) {
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            br_audio_source_fusion_cancel();
            return;
        }
    } else if (br_audio_source_test_parallel && source_job_count > 1u) {
        uint32_t cpu0_ok, worker_ok;
        if (!br_audio_source_test_start(&br_audio_source_queue)) {
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            return;
        }
        cpu0_ok = br_audio_source_queue_run(1u);
        worker_ok = br_audio_source_test_join();
        if (!cpu0_ok || !worker_ok ||
            br_audio_source_queue.completed != br_audio_source_queue.count) {
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            br_audio_source_fusion_cancel();
            return;
        }
        if (!br_audio_source_test_done(source_job_count)) {
            for (p = 0; p < BR_PARTS; ++p)
                for (i = 0; i < n; ++i) bus[p][i] = 0;
            br_audio_source_fusion_cancel();
            return;
        }
    } else if (!br_audio_source_queue_run(br_audio_source_queue_wait_policy())) {
        for (p = 0; p < BR_PARTS; ++p)
            for (i = 0; i < n; ++i) bus[p][i] = 0;
        br_audio_source_fusion_cancel();
        return;
    } else if (!br_audio_source_test_done(source_job_count)) {
        for (p = 0; p < BR_PARTS; ++p)
            for (i = 0; i < n; ++i) bus[p][i] = 0;
        br_audio_source_fusion_cancel();
        return;
    }
#elif defined(FM1_DEVICE) && defined(BR_CPU1_AUDIO)
    {
        uint32_t use_cpu1 = 0u, submitted = 0u, sequence = 0u;
        uint32_t worker_status = FM1_CPU1_WORKER_NOT_READY, worker_result = 0u;
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        uint32_t batches_built = 0u;
#endif
        uint32_t reverse_sources = br_pipeline_enabled && br_pipeline_mode == 2u;
        uint32_t hybrid_sources = br_pipeline_enabled && br_pipeline_mode == 3u;
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        /* This bounded trace covers legacy source assignment with pipeline
         * mode off. Reverse, hybrid, and queue-mode dispatch are unsupported. */
        runtime_trace_chunk = n == BR_BLOCK && br_audio_source_legacy_mode &&
                              !br_pipeline_enabled;
        if (runtime_trace_chunk) {
            fm1_runtime_trace_chunk_begin(source_job_count);
            br_audio_runtime_trace_chunk_active = 1u;
        }
#endif
        if (hybrid_sources) br_engine_pipeline_process_hybrid_pending();
        if (!reverse_sources && !hybrid_sources &&
            !br_audio_source_worker_fault && source_job_count > 1u &&
            fm1_cpu1_worker_available()) {
            if (br_pipeline_enabled) use_cpu1 = 1u;
            else if (br_audio_source_legacy_mode &&
                     !br_audio_source_fx_fusion_active) {
                br_audio_build_source_batches(source_job_count);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
                batches_built = 1u;
#endif
                use_cpu1 = br_audio_legacy_batches[1].count != 0u;
            } else use_cpu1 = 1u;
        }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (runtime_trace_chunk && !batches_built)
            br_audio_runtime_trace_direct_assignments(source_job_count);
#endif
        if (use_cpu1) {
            void *context = br_pipeline_enabled || br_audio_source_fx_fusion_active ?
                (void *)&br_audio_source_queue :
                br_audio_source_legacy_mode ?
                (void *)&br_audio_legacy_batches[1] : (void *)&br_audio_source_queue;
            if (context == &br_audio_source_queue && BR_POLY_STANDARD_GRAPH &&
                br_audio_source_can_publish_late(n, source_job_count)) {
                br_audio_source_publication_enabled = 1u;
                br_audio_source_publish();
            }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (runtime_trace_chunk)
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_SUBMIT_BEGIN);
#endif
            BR_IDLE_STAMP(12);
            worker_status = fm1_cpu1_worker_submit_audio_batch(
                context, &sequence);
            submitted = worker_status == FM1_CPU1_WORKER_OK;
            if (!submitted) br_audio_source_publication_enabled = 0u;
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (runtime_trace_chunk)
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_SUBMIT_END);
#endif
        }
        /* The plan is valid only with two confirmed owners. A failed submit
         * never published a worker context, so CPU0 can safely use the legacy
         * dynamic queue after clearing the plan. */
        if (br_audio_source_queue.fixed_plan_active &&
            (!use_cpu1 || !submitted))
            br_audio_fixed_plan_disable();
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (runtime_trace_chunk && !use_cpu1) {
            /* No worker was eligible: preserve the complete marker schema with
             * explicit zero-duration submit and wait intervals. */
            fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_SUBMIT_BEGIN);
            fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_SUBMIT_END);
        }
        if (runtime_trace_chunk && (!use_cpu1 || !submitted))
            fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_CPU0_BATCH_BEGIN);
#endif
        if (!br_audio_source_dispatch_local(reverse_sources || hybrid_sources,
                use_cpu1, submitted)) {
            br_audio_source_worker_fault = 1u;
            BR_AUDIO_FAULT_SITE(BR_AUDIO_FAULT_CPU0_QUEUE);
            if (hybrid_sources)
                return; /* Do not read current buses while C1 may own a job. */
        }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
        if (runtime_trace_chunk && (!use_cpu1 || !submitted)) {
            fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_CPU0_BATCH_END);
            /* The failed submit path falls back to a complete local render. */
            br_audio_runtime_trace_chunk_active = 0u;
            if (!submitted) {
                /* There is no worker to wait for after local fallback. */
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_WAIT_BEGIN);
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_WAIT_END);
            }
        }
#endif
        if (use_cpu1 && submitted) {
            uint32_t cpu0_ok;
            uint32_t c1_extended = 0u;
            uint32_t fixed_complete = 1u;
            if (br_pipeline_enabled) {
                br_engine_pipeline_process_pending();
                cpu0_ok = 1u;
            } else if (br_audio_source_legacy_mode &&
                       !br_audio_source_fx_fusion_active) {
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
                if (runtime_trace_chunk)
                    fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_CPU0_BATCH_BEGIN);
#endif
                cpu0_ok = br_audio_run_source_batch_cpu0(&br_audio_legacy_batches[0]);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
                if (runtime_trace_chunk)
                    fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_CPU0_BATCH_END);
#endif
            } else {
                late_deadline = br_audio_source_queue.deadline_tick;
                cpu0_ok = br_audio_source_queue_run_internal(
                    br_audio_source_queue_wait_policy(),
                    br_audio_source_fx_fusion_active && !br_pipeline_enabled ?
                        &late_job : 0);
            }
            BR_IDLE_STAMP(13);
            uint32_t join_timeout = br_audio_source_join_timeout_ticks();
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (runtime_trace_chunk)
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_WAIT_BEGIN);
#endif
/* With polyphony support (BR_POLY_SUPPORT, product.h: any polyphonic build, and
 * every SMK-37 build) the four late-owner selectors below also require the
 * standard (non-polyphonic) graph. Same tokens as smk37-import's
 * "BR_POLY_STANDARD_GRAPH && BR_AUDIO_C1_LATE_OWNER_KNOWN"; the FM-1 text of
 * the selectors stays unchanged (tests/run_target_wait_orchestration.py
 * extracts it). Restored after the last selector. */
#undef BR_AUDIO_C1_LATE_OWNER_KNOWN
#define BR_AUDIO_C1_LATE_OWNER_KNOWN BR_POLY_STANDARD_GRAPH && \
    (BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER)
            if (BR_AUDIO_C1_LATE_OWNER_KNOWN && BR_AUDIO_FUSION_ONLY_BUILD &&
                BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
                BR_BLOCK == FM1_AUDIO_HALF_FRAMES &&
                (cpu0_ok == BR_AUDIO_QUEUE_OK ||
                 cpu0_ok == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                 cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                br_audio_source_fx_fusion_active && !br_pipeline_enabled &&
                !br_audio_source_queue.fixed_plan_active && br_audio_graph_count_ok(source_job_count)) {
                /* A soft cutoff is not proof that C1 is hung. Observe without
                 * resetting until that cutoff, then extend only for the exact
                 * already-claimed finalizer after a deadline-bounded lock retry. */
                uint32_t hard_deadline = late_deadline + FM1_AUDIO_HALF_TICKS;
                uint32_t soft = fm1_cpu1_worker_poll_until(
                    sequence, late_deadline, &worker_result);
                if (soft == FM1_CPU1_WORKER_OK) {
                    /* The matching completion was acquired before cutoff;
                     * record the ordinary successful join without resetting. */
                    worker_status = fm1_cpu1_worker_wait(sequence, 1u,
                                                          &worker_result);
                } else if (fm1_cpu1_worker_fault ||
                           br_engine_pipeline_uncontained_fault_get() ||
                           br_audio_source_worker_fault || !sequence ||
                           fm1_cpu1_worker_mailbox.cpu_id != 1u ||
                           fm1_cpu1_worker_mailbox.request_seq != sequence ||
                           fm1_cpu1_worker_mailbox.task_id !=
                               FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
                           fm1_cpu1_worker_mailbox.task_context !=
                               (uint32_t)(uintptr_t)&br_audio_source_queue) {
                    worker_status = FM1_CPU1_WORKER_TIMEOUT;
                } else if (br_audio_source_publication_enabled) {
                    /* The already-submitted worker may be retiring a claimed
                     * job. Do not hold its queue lock or sample mutable job
                     * state; the joined graph audit below is authoritative. */
                    worker_status = fm1_cpu1_worker_wait_until(
                        sequence, hard_deadline, &worker_result);
                } else {
                    c1_extended = br_audio_source_c1_late_preflight(
                        bus, n, source_job_count, late_deadline, hard_deadline,
                        &fm1_cpu1_worker_mailbox.done_seq, sequence);
                    if (c1_extended == BR_AUDIO_C1_PREFLIGHT_CLAIMED ||
                        c1_extended == BR_AUDIO_C1_PREFLIGHT_COMPLETE)
                        worker_status = fm1_cpu1_worker_wait_until(
                            sequence, hard_deadline, &worker_result);
                    else {
                        /* Terminal means the original budget/spin guard was
                         * exhausted. Record once without sampling C1 again;
                         * the existing common failure path holds/resets it. */
                        if (c1_extended == BR_AUDIO_C1_PREFLIGHT_TERMINAL)
                            fm1_cpu1_worker_note_terminal_timeout(sequence);
                        worker_status = c1_extended == BR_AUDIO_C1_PREFLIGHT_INVALID ?
                            br_audio_c1_late_wait(sequence, late_deadline, &worker_result) :
                            FM1_CPU1_WORKER_TIMEOUT;
                    }
                }
            } else {
                if (BR_AUDIO_C1_LATE_OWNER_KNOWN && BR_AUDIO_FUSION_ONLY_BUILD &&
                    BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
                    BR_BLOCK == FM1_AUDIO_HALF_FRAMES &&
                    cpu0_ok == BR_AUDIO_QUEUE_COMPLETE_LATE &&
                    br_audio_source_fx_fusion_active && !br_pipeline_enabled &&
                    !br_audio_source_queue.fixed_plan_active && br_audio_graph_count_ok(source_job_count)) {
                    if (fm1_cpu1_worker_fault ||
                        br_engine_pipeline_uncontained_fault_get() ||
                        br_audio_source_worker_fault) {
                        worker_status = FM1_CPU1_WORKER_TIMEOUT;
                    } else if (!br_audio_source_c0_late_ack_ready(
                                   bus, n, source_job_count, late_deadline,
                                   &fm1_cpu1_worker_mailbox, sequence, &late_job)) {
                        worker_status = br_audio_c1_late_wait(sequence, late_deadline, &worker_result);
                    } else {
                        worker_status = fm1_cpu1_worker_wait_until(
                            sequence, late_deadline + FM1_AUDIO_HALF_TICKS,
                            &worker_result);
                    }
                }
                else if (BR_AUDIO_C1_LATE_OWNER_KNOWN && BR_AUDIO_FUSION_ONLY_BUILD &&
                    BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
                    BR_BLOCK == FM1_AUDIO_HALF_FRAMES &&
                    (cpu0_ok == BR_AUDIO_QUEUE_OK ||
                     (br_audio_source_publication_enabled &&
                      cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED)) &&
                    br_audio_source_fx_fusion_active && !br_pipeline_enabled &&
                    br_audio_source_queue.fixed_plan_active && source_job_count == 8u) {
                    uint32_t soft = fm1_cpu1_worker_poll_until(
                        sequence, late_deadline, &worker_result);
                    if (soft == FM1_CPU1_WORKER_OK) {
                        worker_status = fm1_cpu1_worker_wait(
                            sequence, 1u, &worker_result);
                    } else if (fm1_cpu1_worker_fault ||
                               br_engine_pipeline_uncontained_fault_get() ||
                               br_audio_source_worker_fault || !sequence ||
                               fm1_cpu1_worker_mailbox.cpu_id != 1u ||
                               fm1_cpu1_worker_mailbox.request_seq != sequence ||
                               fm1_cpu1_worker_mailbox.task_id !=
                                   FM1_CPU1_WORKER_TASK_AUDIO_SOURCE_BATCH ||
                               fm1_cpu1_worker_mailbox.task_context !=
                                   (uint32_t)(uintptr_t)&br_audio_source_queue) {
                        worker_status = FM1_CPU1_WORKER_TIMEOUT;
                    } else if (!br_audio_source_publication_enabled &&
                               !br_audio_source_fixed_published_ready(
                                   n, source_job_count, late_deadline,
                                   &fm1_cpu1_worker_mailbox, sequence)) {
                        worker_status = br_audio_c1_late_wait(sequence, late_deadline, &worker_result);
                    } else {
                        worker_status = fm1_cpu1_worker_wait_until(
                            sequence, late_deadline + FM1_AUDIO_HALF_TICKS,
                            &worker_result);
                    }
                }
                else {
                    /* With the fusion graph the budget is the hang limit, not the time to the deadline
                     * (late_deadline is set only on that path); the legacy batches keep their own. */
                    worker_status = br_audio_source_fx_fusion_active && late_deadline ?
                        br_audio_c1_late_wait(sequence, late_deadline, &worker_result) :
                        fm1_cpu1_worker_wait(sequence, join_timeout, &worker_result);
                }
            }
            BR_IDLE_STAMP(14);
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (runtime_trace_chunk)
                fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_WAIT_END);
#endif
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
            if (worker_status == FM1_CPU1_WORKER_OK &&
                (worker_result == BR_AUDIO_QUEUE_OK ||
                 worker_result == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                 worker_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED))
                fm1_audio_cpu1_join_mark(fm1_ticks());
#endif
            if (br_audio_source_queue.fixed_plan_active &&
                worker_status == FM1_CPU1_WORKER_OK)
                fixed_complete = br_audio_fixed_plan_seal_completed();
            if (br_audio_source_publication_enabled) {
                uint32_t completed = 0u;
                uint32_t now = br_audio_source_now();
                uint32_t faults = fm1_cpu1_worker_fault |
                    br_engine_pipeline_uncontained_fault_get() |
                    br_audio_source_worker_fault;
                if ((cpu0_ok != BR_AUDIO_QUEUE_OK &&
                     cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                     cpu0_ok != BR_AUDIO_QUEUE_CUTOFF_DRAINED) ||
                    (worker_result != BR_AUDIO_QUEUE_OK &&
                     worker_result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                     worker_result != BR_AUDIO_QUEUE_CUTOFF_DRAINED) ||
                    worker_status != FM1_CPU1_WORKER_OK ||
                    (br_audio_source_queue.fixed_plan_active &&
                     (cpu0_ok == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                      worker_result == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                      (cpu0_ok == BR_AUDIO_QUEUE_OK &&
                       br_audio_source_queue.fixed_plan_cursor[0] !=
                           br_audio_source_queue.fixed_plan_count[0]) ||
                      (worker_result == BR_AUDIO_QUEUE_OK &&
                       br_audio_source_queue.fixed_plan_cursor[1] !=
                           br_audio_source_queue.fixed_plan_count[1])))) {
                    cpu0_ok = BR_AUDIO_QUEUE_FAILED;
                } else if ((cpu0_ok != BR_AUDIO_QUEUE_OK ||
                            worker_result != BR_AUDIO_QUEUE_OK) &&
                           (int32_t)(now - late_deadline) < 0) {
                    /* Provisional completion is produced only on a soft
                     * cutoff; a contradictory clock/status is not success. */
                    cpu0_ok = BR_AUDIO_QUEUE_FAILED;
                } else if (br_audio_source_joined_graph_valid(
                               bus, n, source_job_count, late_deadline,
                               &fm1_cpu1_worker_mailbox, sequence, worker_status,
                               worker_result, faults, &completed)) {
                    if (completed != source_job_count) {
                        if (cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                            worker_result != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                            (cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED ||
                             worker_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                            (int32_t)(now - late_deadline) >= 0) {
                            br_audio_source_drop_partial(source_job_count,
                                late_deadline, sequence, br_audio_source_now());
                            return;
                        }
                        cpu0_ok = BR_AUDIO_QUEUE_FAILED;
                    } else {
                        complete_watch = 1u;
                        late_sequence = sequence;
                        cpu0_ok = BR_AUDIO_QUEUE_OK;
                        worker_result = BR_AUDIO_QUEUE_OK;
                    }
                } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
            } else if (BR_AUDIO_C1_LATE_OWNER_KNOWN && BR_AUDIO_FUSION_ONLY_BUILD &&
#undef BR_AUDIO_C1_LATE_OWNER_KNOWN
#define BR_AUDIO_C1_LATE_OWNER_KNOWN \
    (BR_AUDIO_FUSION_JOB_TIMING_DIAG || BR_AUDIO_FUSION_EWMA_SCHEDULER)
                BR_AUDIO_FUSION_FOUR_WAY_KIT && n == BR_BLOCK &&
                BR_BLOCK == FM1_AUDIO_HALF_FRAMES &&
                fixed_complete &&
                c1_extended != BR_AUDIO_C1_PREFLIGHT_CLAIMED &&
                worker_status == FM1_CPU1_WORKER_OK &&
                (worker_result == BR_AUDIO_QUEUE_OK ||
                 worker_result == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                 worker_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                (cpu0_ok == BR_AUDIO_QUEUE_OK ||
                 cpu0_ok == BR_AUDIO_QUEUE_PUBLISHED_COMPLETE ||
                 cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                !(cpu0_ok == BR_AUDIO_QUEUE_CUTOFF_DRAINED &&
                  worker_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                (!br_audio_source_queue.fixed_plan_active ||
                 (worker_result == BR_AUDIO_QUEUE_OK &&
                  cpu0_ok == BR_AUDIO_QUEUE_OK)) &&
                br_audio_source_fx_fusion_active && !br_pipeline_enabled &&
                br_audio_graph_count_ok(source_job_count)) {
                if (br_audio_source_complete_watch_valid(
                        bus, n, source_job_count, late_deadline,
                        &fm1_cpu1_worker_mailbox, sequence, worker_status,
                        worker_result, fm1_cpu1_worker_fault |
                            br_engine_pipeline_uncontained_fault_get() |
                            br_audio_source_worker_fault)) {
                    complete_watch = 1u;
                    late_sequence = sequence;
                    late_executor = br_audio_source_jobs[7].executor_core;
                    /* Provisional completion is never ordinary success until
                     * this matching join and full graph/fusion validation. */
                    cpu0_ok = BR_AUDIO_QUEUE_OK;
                    worker_result = BR_AUDIO_QUEUE_OK;
                } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
            }
            if (!br_audio_source_publication_enabled &&
                c1_extended == BR_AUDIO_C1_PREFLIGHT_CLAIMED) {
                FM1_CPU1_WORKER_BARRIER();
                if (cpu0_ok != BR_AUDIO_QUEUE_PUBLISHED_COMPLETE &&
                    br_audio_source_late_join_valid(
                        &fm1_cpu1_worker_mailbox, sequence, worker_status,
                        worker_result, BR_AUDIO_QUEUE_COMPLETE_LATE,
                        fm1_cpu1_worker_fault |
                            br_engine_pipeline_uncontained_fault_get() |
                            br_audio_source_worker_fault) &&
                    br_audio_source_c1_late_read(sequence, late_deadline,
                                                 br_audio_source_now(),
                                                 &late_job) &&
                    br_audio_source_jobs[7].executor_core == 1u &&
                    br_audio_source_accept_complete_late(
                        bus, n, source_job_count, late_deadline, &late_job)) {
                    cpu0_ok = BR_AUDIO_QUEUE_OK;
                    worker_result = BR_AUDIO_QUEUE_OK; /* validated completion */
                    late_sequence = sequence;
                    late_executor = 1u;
                    late_accepted = 1u;
                } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
            }
            if (cpu0_ok == BR_AUDIO_QUEUE_COMPLETE_LATE) {
                FM1_CPU1_WORKER_BARRIER();
                if ((worker_result == BR_AUDIO_QUEUE_OK ||
                     worker_result == BR_AUDIO_QUEUE_CUTOFF_DRAINED) &&
                    br_audio_source_late_join_valid(
                        &fm1_cpu1_worker_mailbox, sequence, worker_status,
                        worker_result, worker_result, fm1_cpu1_worker_fault |
                            br_engine_pipeline_uncontained_fault_get() |
                            br_audio_source_worker_fault) &&
                    (!BR_AUDIO_C1_LATE_OWNER_KNOWN ||
                     br_audio_source_jobs[7].executor_core == 0u) &&
                    br_audio_source_accept_complete_late(
                        bus, n, source_job_count, late_deadline, &late_job)) {
                    cpu0_ok = BR_AUDIO_QUEUE_OK;
                    worker_result = BR_AUDIO_QUEUE_OK;
                    late_sequence = sequence;
                    late_accepted = 1u;
                } else cpu0_ok = BR_AUDIO_QUEUE_FAILED;
            }
            if (
                !fixed_complete ||
                cpu0_ok != BR_AUDIO_QUEUE_OK || worker_status != FM1_CPU1_WORKER_OK ||
                worker_result != 1u ||
                ((!br_audio_source_legacy_mode || br_audio_source_fx_fusion_active) &&
                 br_audio_source_queue.completed != br_audio_source_queue.count)) {
                uint32_t abort_status;
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
                uint32_t reset_request_tick;
#endif
                uint32_t reset_confirmed;
                /* A late but healthy CPU1 (it completed its job, reported normally, nothing else is
                 * wrong) is not a hang: drop this block like any partial drop (counted as a late drop)
                 * and keep CPU1. Only a CPU1 that has not completed by the hang limit, or that failed,
                 * reaches the reset below. */
                if ((int32_t)(br_audio_source_now() - late_deadline) >= 0 &&
                    br_audio_c1_late_healthy(sequence)) {
                    br_audio_source_drop_partial(source_job_count, late_deadline, sequence,
                                                 br_audio_source_now());
                    return;
                }
                br_audio_source_worker_fault = 1u;
                BR_AUDIO_FAULT_SITE(BR_AUDIO_FAULT_SOURCE_JOIN);
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
                reset_request_tick = br_audio_job_timing_now();
#endif
                abort_status = fm1_cpu1_worker_abort_hold_reset();
                reset_confirmed = br_pipeline_note_worker_reset(
                    abort_status == FM1_CPU1_WORKER_OK);
                if (reset_confirmed) {
#if BR_AUDIO_FAILURE_JOB_PROFILE_DIAG
                    br_audio_failure_job_profile_capture_after_reset(
                        reset_confirmed, reset_request_tick,
                        failure_queue_origin_tick, n,
                        failure_queue_origin_estimated,
                        failure_queue_source_start_valid ?
                            failure_queue_source_start_tick :
                            failure_queue_origin_tick,
                        !failure_queue_source_start_valid);
#endif
                    br_audio_source_fusion_cancel();
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
                    if (runtime_trace_chunk)
                        br_audio_runtime_trace_chunk_active = 0u;
#endif
                    for (p = 0; p < BR_PARTS; ++p) {
                        for (i = 0; i < n; ++i) bus[p][i] = 0;
                        br_stop_part(p);
                    }
                    memset(br_comp_key, 0, sizeof br_comp_key);
                } /* Otherwise CPU1 may still own its jobs, frame, and stack. */
                return;
            }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
            if (runtime_trace_chunk)
                br_audio_runtime_trace_chunk_active = 0u;
#endif
        }
        if (br_audio_source_fx_fusion_active && br_audio_source_worker_fault) {
            if (!br_engine_pipeline_uncontained_fault_get())
                br_audio_source_fusion_cancel();
            return;
        }
    }
#else
    /* No resident worker: dependencies preserve the exact source-state order. */
    br_audio_fixed_plan_disable();
    if (!br_audio_source_queue_run(1u)) {
        for (p = 0; p < BR_PARTS; ++p)
            for (i = 0; i < n; ++i) bus[p][i] = 0;
        return;
    }
#endif
    BR_IDLE_STAMP(15);
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    br_gap_stamp[0] = fm1_ticks();
#endif
    br_post_join.history = br_audio_source_fx_fusion_active &&
        br_audio_source_queue.completed == br_audio_source_queue.count;
    br_post_join.history_count = br_audio_source_queue.completed;
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    br_gap_stamp[1] = fm1_ticks();
#endif
#if BR_AUDIO_FUSION_JOB_TIMING_DIAG
    if (br_audio_source_fx_fusion_active &&
        br_audio_source_queue.completed == br_audio_source_queue.count)
        br_audio_job_timing_seal(br_audio_source_queue.completed);
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
    if (runtime_trace_chunk)
        fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_MERGE_BEGIN);
#endif
    if (!br_audio_source_fx_fusion_active) for (p = 0; p < BR_PARTS; ++p) {
        if (br_mode[p] == 4u) {
            for (i = 0; i < n; ++i) {
                uint32_t lane;
                int32_t sample = 0, key_sample = 0;
                for (lane = 0u; lane < BR_AUDIO_KIT_JOB_LANES; ++lane) {
                    int32_t *key = br_audio_kit_key_output(
                        p, lane, br_audio_kit_key_lane_mask(lane));
                    sample += br_audio_kit_partial[0][lane][i];
                    if (key) key_sample += key[i];
                }
                br_comp_key_row(p)[i] = key_sample;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
                if (br_mode[p] == 4u) {
                    if (sample > 32767) sample = 32767;
                    if (sample < -32768) sample = -32768;
                }
#endif
                bus[p][i] = sample;
            }
        }
    }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED
    if (runtime_trace_chunk)
        fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_MERGE_END);
#endif
#else
    for (p = 0; p < BR_PARTS; ++p) {
        if (br_mode[p] == 4u) {
#if BR_AUDIO_FUSION_FOUR_WAY_KIT
            for (uint32_t lane = 0u; lane < BR_DRUM_LANES; ++lane)
                br_engine_source_part(p, br_audio_kit_partial[0][lane],
                    br_audio_kit_key_output(p, lane, 1u << lane), n,
                    1u << lane);
#else
            br_engine_source_part(p, br_audio_kit_partial[0][0],
                br_audio_kit_key_output(p, 0u, BR_KIT_LANES_A), n,
                BR_KIT_LANES_A);
            br_engine_source_part(p, br_audio_kit_partial[0][1],
                br_audio_kit_key_output(p, 1u, BR_KIT_LANES_B), n,
                BR_KIT_LANES_B);
#endif
            for (i = 0; i < n; ++i) {
                uint32_t lane;
                int32_t sample = 0, key_sample = 0;
                for (lane = 0u; lane < BR_AUDIO_KIT_JOB_LANES; ++lane) {
                    int32_t *key = br_audio_kit_key_output(
                        p, lane, br_audio_kit_key_lane_mask(lane));
                    sample += br_audio_kit_partial[0][lane][i];
                    if (key) key_sample += key[i];
                }
                br_comp_key_row(p)[i] = key_sample;
#if defined(BR_ENABLE_PLAITS) && BR_ENABLE_PLAITS
                if (br_mode[p] == 4u) {
                    if (sample > 32767) sample = 32767;
                    if (sample < -32768) sample = -32768;
                }
#endif
                bus[p][i] = sample;
            }
        } else {
            br_engine_source_part(p, bus[p], 0, n, BR_DRUM_ALL_MASK);
        }
    }
#endif
#if defined(FM1_DEVICE)
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    br_diagnostic_synth_ticks += fm1_ticks() - source_wall_start;
#endif
    br_audio_publish_source_cost_diagnostics();
#endif
    /* The worker jobs have joined and the partial lane buffers are stable. */
#if defined(BR_SPLIT_AUDIO)
    br_audio_kit_meter_capture(n, br_mode[BR_DRUM_PART]);
#else
    br_audio_kit_meter_capture(n, br_mode[BR_DRUM_PART]);
#endif
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    br_gap_stamp[2] = fm1_ticks();
#endif
#if BR_AUDIO_RUNTIME_TRACE_ENABLED && defined(BR_SPLIT_AUDIO)
    if (runtime_trace_chunk)
        fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_POST_BEGIN);
#endif
    if (br_audio_source_fx_fusion_active) {
        for (p = 0; p < BR_PARTS; ++p)
            osc_block[p] = br_audio_fused_osc_block[p];
    } else {
        for (p = 0; p < BR_PARTS; ++p)
            osc_block[p] = br_engine_post_part(p, bus, n);
    }
#if BR_AUDIO_RUNTIME_TRACE_ENABLED && defined(BR_SPLIT_AUDIO)
    if (runtime_trace_chunk)
        fm1_runtime_trace_mark(FM1_RUNTIME_TRACE_MARK_POST_END);
#endif
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    br_gap_stamp[3] = fm1_ticks();
#endif
    br_post_join.bus = bus;
    br_post_join.n = n;
    for (p = 0; p < BR_PARTS; ++p) br_post_join.osc[p] = osc_block[p];
    br_post_join.pending = BR_POST_PENDING;
    BR_IDLE_STAMP(16);
#if defined(FM1_DEVICE) && (!defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS)
    br_gap_stamp[4] = fm1_ticks();
#endif
#ifdef BR_SPLIT_AUDIO
    if (!late_accepted && complete_watch) {
#if defined(BR_C1_LATE_COMPLETION_TEST)
        { extern void br_audio_source_test_tail_boundary(void);
          br_audio_source_test_tail_boundary(); }
#endif
        uint32_t after_tail = br_audio_source_now();
        if ((int32_t)(after_tail - late_deadline) >= 0) {
            late_job.index = br_audio_source_publication_enabled ? UINT32_MAX : 7u;
            late_job.returned_tick = UINT32_MAX; /* no callback return timestamp */
            late_job.cutoff_tick = after_tail;
            if (br_audio_source_publication_enabled) late_executor = UINT32_MAX;
            late_accepted = 1u;
        }
    }
    if (late_accepted) {
        br_engine_post_join_run();      /* no FX stage follows a drop */
        /* Source state and modulation advanced exactly once. Master FX and
         * the DMA output are intentionally left for the drop caller. */
        br_audio_source_fusion_cancel();
        br_audio_late_last_index = late_job.index;
        br_audio_late_last_count = source_job_count;
        br_audio_late_last_deadline = late_deadline;
        br_audio_late_last_return = late_job.returned_tick;
        br_audio_late_last_sequence = late_sequence;
        br_audio_late_last_core = late_executor;
        br_audio_late_last_cutoff = late_job.cutoff_tick;
        ++br_audio_late_drop_count;
        br_audio_late_render = 1u;
    }
#endif
}

#if defined(BR_MIDI_CLOCK) && BR_MIDI_CLOCK
/* Called on the audio owner, once per DMA edge it sees. The caller supplies writable lead, including any
 * pipeline block. It may leave an edge unreported only when that half was not rendered (a dropped late
 * block, the late resync's repeat): br_engine_clock_dma_edge then rides out one such edge; it must still
 * invalidate on faults, pipeline changes and any half whose render did not advance render_frame. */
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
BR_AUDIO_API void br_engine_clock_diag_snapshot(uint32_t out[23])
{
    uint32_t i;
    out[0] = 2u; out[1] = 1u;
    for (i = 0u; i < 5u; ++i) out[2u + i] = br_clock_fail_count[i];
    out[7] = br_clock_last_failure;
    out[8] = br_midi_clock_active;
    out[9] = br_clock_experiment.enabled;
    out[10] = br_midi_clock_bpm;
    out[11] = br_playing;
    out[12] = br_midi_clock_enabled;
    out[13] = br_clock_f8_processed; out[14] = br_clock_f8_rejected;
    out[15] = br_clock_f8_suspect; out[16] = br_clock_interval_count;
    out[17] = br_clock_interval_sum; out[18] = br_clock_interval_last;
    out[19] = br_clock_interval_min; out[20] = br_clock_interval_max;
    out[21] = (uint32_t)br_clock_experiment.follower.period_q16;
    out[22] = (uint32_t)(br_clock_experiment.follower.period_q16 >> 32u);
}
#endif
#define BR_CLOCK_LATE_HALVES 32u   /* halves in a row, late or unobserved, the clock anchor rides out (186 ms) */
static void br_clock_dma_invalid_from(uint32_t from)
{
    br_clock_experiment.anchor.valid = 0u;
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
    br_clock_prev_f8_valid = 0u;
#endif
    br_clock_fail(BR_CLOCK_FAIL_ANCHOR | BR_CLOCK_ANCHOR_AT(from));
}
BR_AUDIO_API void br_engine_clock_dma_invalid(void) { br_clock_dma_invalid_from(BR_CLOCK_ANCHOR_SERVICE); }
BR_COLD_SIZE BR_AUDIO_API uint32_t br_engine_clock_stop_word(void) { return br_clock_stop_word; }
BR_COLD_SIZE BR_AUDIO_API void br_engine_clock_dma_edge(uint32_t tick, uint32_t half, uint32_t lead_frames)
{
    if (!br_clock_experiment.anchor.valid) {
#if !defined(FM1_DEVELOPMENT_DIAGNOSTICS) || FM1_DEVELOPMENT_DIAGNOSTICS
        br_clock_prev_f8_valid = 0u;
#endif
        uint32_t song_position = br_clock_experiment.song_position;
        memset(&br_clock_experiment, 0, sizeof br_clock_experiment);
        br_clock_experiment.song_position = song_position;
        fm1_mc_init(&br_clock_experiment.follower, FS);
        br_clock_experiment.follower.period_q16 =
            fm1_clock_div64((uint64_t)br_tempo_quarter_frames() << 16, 24u, 0);
        br_clock_experiment.lead_frames = lead_frames;
        /* Keep room for receipt timestamps just before the first observed
         * edge. The mapper accepts at most two seconds of age; four seconds
         * of epoch pre-roll prevents valid events mapping below frame zero. */
        br_clock_experiment.render_frame = (uint64_t)FS * 4u + lead_frames;
        if (!fm1_mct_anchor_init(&br_clock_experiment.anchor, 24000000u, FS,
                FM1_AUDIO_HALF_FRAMES, 1000u, tick, (uint64_t)FS * 4u, (uint8_t)half))
            br_clock_fail(BR_CLOCK_FAIL_ANCHOR | BR_CLOCK_ANCHOR_AT(BR_CLOCK_ANCHOR_INIT));
    } else {
        /* A late audio block delays the next interrupt, or (dropped) costs one unobserved edge: ride it out
         * (fm1_mct_edge_late) rather than stop the transport, up to BR_CLOCK_LATE_EDGES in a row. A half
         * that went by without a render moves the render frame on with the playback frame, as a dropout. */
        int edge = lead_frames != br_clock_experiment.lead_frames ? 0 :
            fm1_mct_edge_late(&br_clock_experiment.anchor, tick, (uint8_t)half,
                              br_clock_experiment.anchor.half_ticks / 2u);
        if (edge == 3) {
            /* On this hardware an overrunning half loses the next interrupt (one pending flag, cleared
             * after the render), so this is the usual case. The next block spans its own half after one
             * nobody heard: the arpeggiator grids restart and the bar check allows that gap. */
            br_clock_experiment.render_frame += br_clock_experiment.anchor.half_frames;
            br_clock_experiment.gap_block = 1u;
        }
        if (edge >= 2) {
            br_clock_experiment.late_edges += (uint32_t)edge - 1u;    /* halves: a 3 covers two */
            if (br_clock_experiment.late_edges > BR_CLOCK_LATE_HALVES)
                br_clock_dma_invalid_from(BR_CLOCK_ANCHOR_LATE);   /* more than the ride-out allows */
        } else if (edge) br_clock_experiment.late_edges = 0u;
        else br_clock_dma_invalid_from(BR_CLOCK_ANCHOR_EDGE);
    }
}
/* Invoke in the source-setting transaction, with the same Timer4 epoch as
 * MIDI receipt. This invalidates older transport messages, not note events. */
BR_AUDIO_API void br_engine_clock_source_changed(uint32_t tick)
{
    (void)tick;
    ++br_midi_clock_generation;
    RING_PUBLISH();
}
/* Foreground producer; timestamp and status use the same ordered ring as
 * note/transport events. CLOCK SOURCE (owner, 7 Dec 2026): OFF and SEND take neither the clock nor START,
 * STOP or CONTINUE; CLOCK (br_midi_clock_hand) takes the clock only and leaves PLAY and STOP to the player
 * (br_engine_clock_hand_start); CLOCK/PLAY takes both. */
static uint32_t br_clock_hand_tick;      /* foreground: the last clock pulse passed on, and its generation + 1 */
static uint32_t br_clock_hand_generation;
BR_COLD_SIZE BR_AUDIO_API void br_engine_clock_midi_event(uint8_t status, uint32_t tick, uint32_t generation)
{
    if (generation != br_midi_clock_generation || !br_midi_clock_enabled) return;
    if (br_midi_clock_hand && status != 0xF8u) return;
    if (status == BR_CLOCK_SPP_ZERO || status == 0xF2u || status == 0xF8u ||
        status == 0xFAu || status == 0xFBu || status == 0xFCu)
        br_enqueue_timed(0x100u | status, tick);
    if (status == 0xF8u) { br_clock_hand_tick = tick; br_clock_hand_generation = generation + 1u; }
}
/* CLOCK: PLAY by hand starts the sequencer on the next clock pulse, in step with the clock, as a START that
 * came with the last pulse would (it takes that pulse's time, so the follower's events stay in order).
 * 0: no clock has arrived since CLOCK SOURCE was set. */
BR_COLD_SIZE BR_AUDIO_API uint32_t br_engine_clock_hand_start(void)
{
    if (!br_midi_clock_enabled || !br_midi_clock_hand || br_clock_hand_generation != br_midi_clock_generation + 1u)
        return 0u;
    br_enqueue_timed(0x100u | 0xFAu, br_clock_hand_tick);
    return 1u;
}
#endif

/* For the click track (metronome_click.h), read by the block driver between blocks. */
BR_COLD_SIZE BR_AUDIO_API uint32_t br_engine_metro_frames(void) { return br_metro_frames; }
BR_COLD_SIZE BR_AUDIO_API uint32_t br_engine_quarter_frames(void) { return br_tempo_quarter_frames(); }

/* A single incoming note may fan out to all seven destinations, with up to three
 * synth offs first on a retrigger. Leave a full dispatch's room in the audio FIFO. */
BR_AUDIO_API uint32_t br_engine_midi_room(void)
{
    return br_event_write - br_event_read <= BR_EVENT_CAP - 10u;
}

BR_AUDIO_API void br_engine_midi_transport(uint8_t status)
{
    if (status == 0xFAu || status == 0xFBu || status == 0xFCu)
        br_enqueue(status); /* operation zero: ordered transport command */
}

#if BR_POLY_SIZE_CONSTRAINED
/* FM-1 polyphony (size-constrained): the four note entry points share one body.
 * Same checks and the same event word as the separate bodies below: an untagged
 * call is tag 0, a tagged call needs 0 < tag < 0x4000, a note on needs a velocity. */
BR_POLY_COLD static void br_engine_note_enqueue(uint32_t op, uint32_t part, uint32_t note,
                                                uint32_t velocity, uint32_t tag)
{
    if (part < BR_PARTS && note < 128u && (op != BR_EVENT_ON || velocity) && tag < 0x4000u)
        br_enqueue_timed(br_pack_event(op, part, note, velocity) | tag, br_note_due_next);
}
BR_AUDIO_API void br_engine_note_on(uint32_t part, uint32_t note, uint32_t velocity)
{
    br_engine_note_enqueue(BR_EVENT_ON, part, note, velocity, 0u);
}
BR_AUDIO_API void br_engine_note_off(uint32_t part, uint32_t note)
{
    br_engine_note_enqueue(BR_EVENT_OFF, part, note, 0u, 0u);
}
BR_AUDIO_API void br_engine_note_on_tagged(uint32_t part, uint32_t note, uint32_t velocity, uint32_t tag)
{
    if (tag) br_engine_note_enqueue(BR_EVENT_ON, part, note, velocity, tag);
}
BR_AUDIO_API void br_engine_note_off_tagged(uint32_t part, uint32_t note, uint32_t tag)
{
    if (tag) br_engine_note_enqueue(BR_EVENT_OFF, part, note, 0u, tag);
}
#else
BR_AUDIO_API void br_engine_note_on(uint32_t part, uint32_t note, uint32_t velocity)
{
    if (part < BR_PARTS && note < 128u && velocity)
        br_enqueue_timed(br_pack_event(BR_EVENT_ON, part, note, velocity), br_note_due_next);
}

BR_AUDIO_API void br_engine_note_off(uint32_t part, uint32_t note)
{
    if (part < BR_PARTS && note < 128u)
        br_enqueue_timed(br_pack_event(BR_EVENT_OFF, part, note, 0), br_note_due_next);
}

BR_AUDIO_API void br_engine_note_on_tagged(uint32_t part, uint32_t note, uint32_t velocity, uint32_t tag)
{
    if (part < BR_PARTS && note < 128u && velocity && tag && tag < 0x4000u)
        br_enqueue_timed(br_pack_event(BR_EVENT_ON, part, note, velocity) | tag, br_note_due_next);
}
BR_AUDIO_API void br_engine_note_off_tagged(uint32_t part, uint32_t note, uint32_t tag)
{
    if (part < BR_PARTS && note < 128u && tag && tag < 0x4000u)
        br_enqueue_timed(br_pack_event(BR_EVENT_OFF, part, note, 0u) | tag, br_note_due_next);
}
#endif /* BR_POLY_SIZE_CONSTRAINED */

BR_AUDIO_API void br_engine_part_off(uint32_t part)
{
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    if (part < BR_PARTS) br_audio_fixed8_foreground_invalidate();
#endif
    if (part < BR_PARTS) br_enqueue(br_pack_event(BR_EVENT_STOP, part, 0, 0));
}

BR_AUDIO_API void br_engine_all_off(void)
{
#if BR_AUDIO_FOREGROUND_FIXED8_PLAN
    br_audio_fixed8_foreground_invalidate();
#endif
    br_enqueue(br_pack_event(BR_EVENT_STOP, 3u, 127u, 127u));
}

BR_AUDIO_API int br_engine_quiet(void)
{
    uint32_t p;
    if (br_event_read != br_event_write || br_panic_parts) return 0;
    for (p = 0; p < BR_PARTS; ++p) if (!br_quiet_part[p]) return 0;
#if BR_CHORD_VOICE
    if (br_chord_voice_sounding()) return 0;
#endif
    return 1;
}

/* Sample the same signal and signed amount used by the modulation matrix.
 * This is a display-only read; it never advances the audio state. */
BR_POLY_COLD BR_AUDIO_API int32_t br_audio_patch_value(uint32_t part, uint32_t slot)
{
    br_mod_state_t state;
    br_route_config_t route;
    int32_t lfo[BR_LFOS];
    uint32_t i;
    if (part >= BR_PARTS || slot >= BR_EFFECTIVE_ROUTES) return 0;
    route = br_cached_mod[part].route[slot];
    if (!route.enabled || !route.amount || !br_mod_source_active(route.source) ||
        !br_mod_target_supported(br_cached_sound[part].preset, route.target)) return 0;
    state = br_mod_state[part];
    state.global_lfo = br_global_lfo_signal();
    for (i = 0; i < BR_LFOS; ++i) {
        uint32_t wave = br_cached_mod[part].lfo[i].wave;
        lfo[i] = br_mod_lfo(&state, i, wave < BR_WAVE_COUNT ? wave : BR_WAVE_SINE);
    }
    return br_mod_source(&state, route.source, (int32_t)br_env[part].amp, lfo) *
        br_mod_clamp_i7(route.amount) / 32767;
}

BR_AUDIO_API uint32_t br_audio_lfo_phase(uint32_t part, uint32_t lfo)
{
    const volatile br_mod_state_t *state;
    if (part >= BR_PARTS || lfo >= BR_LFOS) return 0u;
    state = &br_mod_state[part];
    return state->phase[lfo] >> 25;
}

BR_AUDIO_API uint32_t br_audio_global_lfo_phase(void)
{
    return br_global_lfo_state.phase[0] >> 25;
}

BR_AUDIO_API uint32_t br_audio_global_lfo_target_value(uint32_t target, uint32_t base, uint32_t maximum)
{
    return br_global_lfo_value(target, base, maximum);
}
#if BR_MODEL_MOD
BR_AUDIO_API uint32_t br_audio_model_target(uint32_t part, uint32_t fallback)
{
    if (part < BR_SYNTH_PARTS && br_is_plaits(br_effective_sound[part].preset))
        return br_effective_sound[part].preset - BR_FIRST_PLAITS;
    return fallback;
}
#endif

static br_note_timing_t br_nt = {0};
