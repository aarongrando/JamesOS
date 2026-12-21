/* Shared delay ring ownership on real engine/FX helpers. Worker and reset are
 * simulated; target-only source-queue recovery is not modelled by this host. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define DINGHY_HOST 1
#define BR_SOURCE_QUEUE_TEST 1
#define BR_LATE_COMPLETION_TEST 1
#define BR_C1_LATE_COMPLETION_TEST 1
#define BR_FX_GLOBAL_DELAY 1
#define BR_EARLY_REVERB_TEST 1
uint32_t fm1_cpu1_worker_submit_fx_batch(void *, uint32_t *);
#include "../firmware/src/instrument_audio_unit.c"

volatile uint32_t br_ready;
volatile uint32_t fm1_cpu1_worker_uncontained_fault;
__thread uint32_t test_core_id;
uint32_t br_audio_source_test_parallel;
static uint32_t mock_stream_available, mock_stream_active, mock_reset_held;
static fm1_cpu1_worker_mailbox_t mailbox;
static uint32_t mock_reverb_busy, mock_reverb_timeout;
static void *mock_reverb_context;
uint32_t fm1_cpu1_worker_available(void) { return mock_stream_available; }
uint32_t fm1_cpu1_worker_submit_fx_batch(void *context, uint32_t *sequence)
{
    assert(context);
    if (context == &br_gr_early) {
        if (mock_reverb_busy) return FM1_CPU1_WORKER_BUSY;
        assert(!mock_reverb_context);
        mock_reverb_context = context;
        *sequence = 42u;
    } else {
        mock_stream_active = 1u;
        *sequence = 41u;
    }
    return FM1_CPU1_WORKER_OK;
}
uint32_t fm1_cpu1_worker_wait(uint32_t sequence, uint32_t ticks, uint32_t *result)
{
    if (sequence == 42u) {
        assert(mock_reverb_context && ticks == BR_AUDIO_C1_HANG_TICKS);
        if (mock_reverb_timeout) return FM1_CPU1_WORKER_TIMEOUT;
        *result = br_fx_worker_track_batch(mock_reverb_context);
        mock_reverb_context = NULL;
        return FM1_CPU1_WORKER_OK;
    }
    assert(sequence == 41u);
    *result = 0u;
    return FM1_CPU1_WORKER_TIMEOUT;
}
uint32_t fm1_cpu1_worker_abort_hold_reset(void)
{
    if (!mock_reset_held) {
        fm1_cpu1_worker_uncontained_fault = 1u;
        br_pipeline_uncontained_fault = 1u; /* host lacks the target fault getter */
        return FM1_CPU1_WORKER_TIMEOUT;
    }
    mock_stream_active = 0u;
    return FM1_CPU1_WORKER_OK;
}
uint32_t br_audio_source_test_ticks(void) { return 0u; }
void br_audio_source_test_begin(uint32_t job) { (void)job; }
void br_audio_source_test_end(uint32_t job) { (void)job; }
void br_audio_source_test_reset(uint32_t count) { (void)count; }
uint32_t br_audio_source_test_start(void *queue) { (void)queue; abort(); }
uint32_t br_audio_source_test_join_ticks(uint32_t ticks) { (void)ticks; abort(); }
uint32_t br_audio_source_test_join(void) { abort(); }
uint32_t br_audio_source_test_done(uint32_t count) { (void)count; abort(); }
const fm1_cpu1_worker_mailbox_t *br_audio_source_test_c1_mailbox(void) { return &mailbox; }
const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void) { return &mailbox; }
uint32_t br_audio_source_test_late_sequence(void) { return 0u; }
void br_audio_source_test_validation_boundary(void) {}
void br_audio_source_test_join_boundary(void) {}
void br_audio_source_test_tail_boundary(void) {}
void br_audio_source_test_fixed_snapshot_boundary(void) {}

static int32_t test_bus[BR_PARTS][BR_BLOCK], test_out[BR_BLOCK * 2u];
static void begin(void)
{
    br_audio_source_worker_fault = 0u;
    br_pipeline_uncontained_fault = fm1_cpu1_worker_uncontained_fault = 0u;
    mock_stream_available = mock_stream_active = mock_reset_held = 0u;
    br_engine_init(); br_fx_init(); br_ready = 1u;
    memset(test_bus, 0, sizeof test_bus); memset(test_out, 0, sizeof test_out);
    assert(br_fx_fusion_prepare(test_bus, BR_BLOCK));
    br_audio_source_fx_fusion_active = 1u;
    for (uint32_t i = 0; i < BR_BLOCK; ++i) {
        uint32_t at = (br_gd_block_cursor + i) % (2u * BR_BLOCK);
        br_gd_send[0][at] = 1111; br_gd_send[1][at] = -2222;
    }
    br_gd_have[0] = br_gd_have[1] = 1u;
}
static void assert_ring(int32_t a, int32_t b)
{
    for (uint32_t i = 0; i < BR_BLOCK; ++i) {
        uint32_t at = (br_gd_block_cursor + i) % (2u * BR_BLOCK);
        assert(br_gd_send[0][at] == a && br_gd_send[1][at] == b);
    }
}
/* Compare the prior-block wet rows with the original graph. Alternate
 * refused submits with work held by the second core until the join. */
static void check_early_reverb(void)
{
    enum { blocks = 128 };
    static int32_t reference[blocks][2][BR_BLOCK];
    static br_fx_track_t delay_reference[blocks];
    uint32_t submitted = 0u, local = 0u, nonzero = 0u, prepared = 0u, halves = 0u;
    for (uint32_t pass = 0; pass < 2; ++pass) {
        br_engine_init();
        br_fx_init();
        br_master.global_lfo.depth = 0;
        br_master.reverb_manual = 0;
        br_effective_sound[0].delay = 127u;
        br_part_pending[0].delay_width = 0u;
        br_part_pending[0].delay_short = 1u;
        mock_stream_available = 1u;
        for (uint32_t j = 0; j < blocks; ++j) {
            uint32_t prev = br_gr_cur;
            br_master.reverb_engine = j < 60 ? BR_REVERB_SPACE : BR_REVERB_ROOM;
            br_master.reverb_size = 40 + (j / 13);
            br_master.reverb_decay = 78;
            /* Each manual override returns to the derived key on the next block. */
            br_master.reverb_manual = j == 40 ? 32u :
                (j >= 80 && j < 90 && !(j & 1u)) ? 1u << ((j - 80u) / 2u) : 0u;
            for (uint32_t k = 0; k < 5; ++k) br_master.reverb_extra[k] = 31u + k;
            br_master.global_lfo.target = BR_GLOBAL_TARGET_REVERB_SIZE;
            br_master.global_lfo.depth = j == 50 ? 3u : 0u;
            for (uint32_t p = 0; p < BR_PARTS; ++p) {
                br_gr_have[prev][p] = p == 0 || ((j >> p) & 1u);
                for (uint32_t i = 0; i < BR_BLOCK; ++i)
                    br_gr_send[prev][p][i] = (int32_t)((j * 831u + p * 653u + i * 117u) & 16383u) - 8192;
            }
            /* Feed both cores, including a wide-FIR impulse and both ring halves. */
            /* A prior partial block can put the cursor between the two halves. */
            if (j == 106u) br_gd_cursor += 5u;
            if (j == 110u) br_gd_cursor -= 5u;
            uint32_t old = (br_gd_cursor + BR_BLOCK) % (2u * BR_BLOCK);
            for (uint32_t i = 0; i < BR_BLOCK; ++i) {
                uint32_t at = (old + i) % (2u * BR_BLOCK);
                br_gd_send[0][at] = (int32_t)(j * 331u + i * 79u) - 24000;
                br_gd_send[1][at] = j == 24 && !i ? 600000 : -(int32_t)(i * 14u);
            }
            mock_reverb_busy = (j ^ (j >> 1)) & 1u;
            if (pass) br_gr_start_early();
            if (!j || j == 40 || j == 50) assert(!br_gr_early);
            if (br_gr_early) {
                submitted += !!br_gr_submitted;
                local += !br_gr_submitted;
            }
            assert(br_fx_fusion_prepare(test_bus, BR_BLOCK));
            assert(br_gr_cur == (prev ^ 1u));
            if (j >= 106u && j < 110u) assert(!br_gd_prepared);
            if (br_gd_prepared) {
                halves |= 1u << (old / BR_BLOCK);
                ++prepared;
                assert(pass && br_gr_early && br_gr_submitted);
                assert(br_gd_prepared == br_gd_send[0] + old);
                if (j == 24u) assert(br_gd_wide_fir);
                assert_ring(0, 0);
            }
            br_fx_shared_reverb_separate();
            br_fx_fusion_shared_delay_separate();
            assert(br_gr_wait_early());
            /* Even a delay job with the separate stamp must not run it twice. */
            br_fx_fusion_shared_reverb(BR_BLOCK);
            assert(br_gr_out_seq == br_fx_block_seq);
            br_fx_fusion_shared_delay(BR_BLOCK);
            assert(br_gd_out_seq == br_fx_block_seq);
            if (!pass) delay_reference[j] = br_gd_state;
            else assert(!memcmp(&delay_reference[j], &br_gd_state, sizeof br_gd_state));
            for (uint32_t ch = 0; ch < 2; ++ch) {
                int32_t *row = br_gr_send[prev][BR_GR_WET_L_ROW + ch];
                if (!pass) memcpy(reference[j][ch], row, sizeof reference[j][ch]);
                else assert(!memcmp(row, reference[j][ch], sizeof reference[j][ch]));
                for (uint32_t i = 0; i < BR_BLOCK; ++i) nonzero |= row[i] != 0;
            }
            br_fx_fusion_cancel();
            assert(!br_gr_early && !mock_reverb_context && !br_gd_prepared);
        }
    }
    assert(nonzero && submitted > 40 && local > 40 && prepared > 40 && halves == 3u);
    mock_reverb_busy = 0;
    mock_reverb_timeout = 1;
    br_gr_start_early();
    assert(br_gr_early && mock_reverb_context);
    assert(br_fx_fusion_prepare(test_bus, BR_BLOCK));
    assert(br_gd_prepared);
    assert(!br_gr_wait_early());
    assert(br_gr_early && mock_reverb_context && br_gd_prepared);
    mock_reverb_timeout = 0;
    assert(br_gr_wait_early());
    br_fx_fusion_cancel();
    assert(!br_gd_prepared);
}

int main(void)
{
    check_early_reverb();
    /* An unconfirmed reset latches the gate used by the actual app entry.
     * Its return-before-cancel branch remains target integration coverage. */
    begin();
    assert(!br_pipeline_note_worker_reset(0u));
    assert(br_engine_pipeline_uncontained_fault_get());
    assert(br_fx_fusion_pending); assert_ring(1111, -2222);

    /* Host injection: after a confirmed join, the actual partial-drop path
     * cancels and clears both current producer windows. */
    begin();
    mock_stream_active = 0u;
    br_audio_source_drop_partial(8u, 1000u, 17u, 1001u);
    assert(!br_fx_fusion_pending); assert_ring(0, 0);
    assert(!br_gd_have[0] && !br_gd_have[1]);

    /* A confirmed reset permits the same real source cancel helper. */
    begin();
    mock_reset_held = 1u;
    assert(br_pipeline_note_worker_reset(1u));
    br_audio_source_fusion_cancel();
    assert(!br_fx_fusion_pending); assert_ring(0, 0);

    /* Master stream never acknowledges its job or reset: real FX finish
     * returns through cancellation while mock C1 still owns the stream. The
     * committed send window must stay intact. */
    begin();
    for (uint32_t p = 0; p < BR_PARTS; ++p) br_fx_fusion_done[p] = 1u;
    mock_stream_available = 1u;
    br_gd_run = 1u; /* defeat the all-silent stream shortcut */
    br_fx_process(test_bus, test_out, BR_BLOCK);
    assert(mock_stream_active && fm1_cpu1_worker_uncontained_fault);
    assert(br_audio_source_worker_fault && !br_fx_fusion_pending);
    assert(br_gd_fusion_committed); assert_ring(1111, -2222);
    puts("PASS global delay fault latch, joined/reset cancellation and uncontained stream ownership");
    return 0;
}
