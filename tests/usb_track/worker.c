/* SPDX-License-Identifier: GPL-3.0-only
 * Offline worker protocol. Run the actual stream job at wait, as in
 * test_stream_meter_after_publish.c, or inject failure before it can return. */
#include "worker.inc"

enum { INLINE, BUSY, STREAM, CONTAINED, UNCONTAINED };
static unsigned mode, joins, failures;
static void *job;

uint32_t fm1_cpu1_worker_available(void) { return mode != INLINE; }
uint32_t fm1_cpu1_worker_submit_fx_batch(void *ctx, uint32_t *seq)
{
    assert(!br_usb_track.mono && !br_usb_track.stereo);
    job = ctx;
    *seq = 7;
    return mode == BUSY ? FM1_CPU1_WORKER_BUSY : FM1_CPU1_WORKER_OK;
}

uint32_t fm1_cpu1_worker_wait(uint32_t seq, uint32_t timeout, uint32_t *result)
{
    (void)timeout;
    assert(seq == 7 && !br_usb_track.mono && !br_usb_track.stereo);
    assert(BR_FX_STREAM_LOAD_PRODUCED(&br_fx_finish_stream_job) == BR_BLOCK);
    if (mode >= CONTAINED) return FM1_CPU1_WORKER_TIMEOUT;
    *result = br_fx_worker_track_batch(job);
    assert(!br_usb_track.mono && !br_usb_track.stereo);
    ++joins;
    return FM1_CPU1_WORKER_OK;
}

uint32_t fm1_cpu1_worker_abort_hold_reset(void)
{
    assert(!br_usb_track.mono && !br_usb_track.stereo);
    fm1_cpu1_worker_uncontained_fault = mode == UNCONTAINED;
    ++failures;
    return 0;
}

int main(void)
{
    static int32_t in[BR_PARTS][BR_BLOCK], out[2 * BR_BLOCK];
    br_master.revision = 2;
    br_master.fx.filter = 64;
    br_master_fx_init();
    /* Each test case is independent. The resets only reset the host fake. */
    for (unsigned t = 0; t < 640; ++t) {
        mode = t % 5;
        fm1_cpu1_worker_uncontained_fault = 0;
        br_audio_source_worker_fault = 0;
        br_usb_track.source = (t / 5) % 4 + 1;
        br_usb_track.stereo = NULL;
        br_usb_track.mono = NULL;
        unsigned dry = (t / 20) & 1u, silent = (t / 40) & 1u;
        br_fx_meter_enable((t / 80) & 1u);
        br_compressor_config_t c = BR_COMP_DEFAULTS;
        c.source = (t / 160) % BR_COMP_SOURCE_COUNT;
        c.threshold = 45; c.ratio = 95; c.attack = 20; c.release = 70; c.mix = 127;
        br_comp_snapshot(&c, 2u * (t + 1));
        br_fx_comp_key_part = c.source == BR_COMP_ALL ? BR_PARTS : br_comp_source_part(c.source);
        ++br_fx_block_seq;
        br_gr_run = 1;
        br_gr_out_seq = br_fx_block_seq;
        br_gr_cur = t & 1u;
        for (unsigned i = 0; i < BR_BLOCK; ++i) {
            br_gr_send[br_gr_cur ^ 1u][BR_GR_WET_L_ROW][i] = 445;
            br_gr_send[br_gr_cur ^ 1u][BR_GR_WET_R_ROW][i] = -513;
            for (unsigned p = 0; p < BR_PARTS; ++p) {
                int x = (int)(2179 * (p + 1) + 3 * i);
                br_fx_track_silent_seq[p] = silent ? br_fx_block_seq : br_fx_block_seq - 1;
                br_fx_job_kit[p] = p == BR_DRUM_PART;
                in[p][i] = silent ? 0 : -x;
                if (br_fx_job_kit[p]) br_comp_key_row(p)[i] = in[p][i];
                /* Poison stale rows in both paths that must ignore them. */
                br_fx_track_stereo[p][i][0] = silent || dry ? -123456 : x;
                br_fx_track_stereo[p][i][1] = silent || dry ? 234567 : -2 * x;
            }
        }
        memset(out, 0, sizeof out);
        unsigned pubs = publications;
        br_fx_finish_block(in, out, BR_BLOCK, !dry && !br_comp_bypassed(), dry);
        if (mode >= CONTAINED) {
            assert(br_audio_source_worker_fault && pubs == publications && !br_usb_track.mono && !br_usb_track.stereo);
            continue;
        }
        assert(!br_audio_source_worker_fault && publications == pubs + 1);
        for (unsigned i = 0; i < 2 * BR_BLOCK; ++i) {
            int32_t sample = br_usb_track.stereo ? br_usb_track.stereo[i / 2][i % 2] : br_usb_track.mono ? br_usb_track.mono[i / 2] / 4 : 0;
            assert(sample == before_mix[i]);
            if (silent) assert(!sample);
        }
    }
    assert(joins == 128 && failures == 256 && publications == 384);
    printf("worker 640 blocks, %u joined, %u valid views, %u refusals after timeout\n",
           joins, publications, failures);
}
