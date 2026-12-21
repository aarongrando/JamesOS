/* SPDX-License-Identifier: GPL-3.0-only */
/* Included only by the generated host mixer. */
#if !BR_COMP_FINISH_SUM_FOLD || !BR_AUDIO_FUSION_ONLY_BUILD
#error "A mixer which rewrites its inputs must use an earlier snapshot"
#endif
#include <assert.h>
static uint32_t snapshots, publications, dry_blocks, skipped, nonzero[BR_PARTS];
static int32_t before_mix[2 * BR_BLOCK]; /* independent reference only */
#if !STOCK
/* The oracle copies the contribution on entry, before compressor or meter work.
 * Never use a track's stale stereo row on the silent skip or dry-center path. */
static void snapshot_before_mix(int32_t bus[BR_PARTS][BR_BLOCK], uint32_t n, uint32_t dry)
{
    if (!br_usb_track.source) return;
    const unsigned p = br_usb_track.source - 1u;
    assert(p < BR_PARTS && n <= BR_BLOCK);
    ++snapshots;
    dry_blocks += dry;
    const unsigned silent = br_fx_track_silent_seq[p] == br_fx_block_seq;
    skipped += !dry && silent;
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t k = 0; k < 2; ++k) {
            const int32_t sample = dry ? br_fx_div_pow2(bus[p][i], 2u) :
                silent ? 0 : br_fx_track_stereo[p][i][k];
            before_mix[2 * i + k] = sample;
            nonzero[p] += !!sample;
        }
    }
}
#endif
