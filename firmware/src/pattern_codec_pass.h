/* SPDX-License-Identifier: GPL-3.0-only */
/* Internal: the canonical PSC3 encoder pass (pattern_storage_codec.c), shared by
 * the in-memory encoders and the bounded-source encoder (pattern_codec_source.c).
 * Bytes come from `mem` when it is set, otherwise from `get`, which sets
 * `error` on a failed read. Returns the encoded length; output bytes outside
 * [start, start+cap) are counted but not written. */
#ifndef FM1_PATTERN_CODEC_PASS_H
#define FM1_PATTERN_CODEC_PASS_H
#include <stddef.h>
#include <stdint.h>
typedef struct fm1_codec_bytes fm1_codec_bytes;
struct fm1_codec_bytes {
    const uint8_t *mem;
    uint8_t (*get)(fm1_codec_bytes *, uint32_t);
    int error;
};
size_t fm1_codec_encode_pass(fm1_codec_bytes *in, size_t n, uint8_t *out, size_t start, size_t cap);
/* Retry into the same disposable staging buffer. The first pass has already
 * written the complete PSC3 header. The retry verifies its CRC. */
size_t fm1_codec_retry_pass(fm1_codec_bytes *, size_t, uint8_t *, size_t);
#endif
