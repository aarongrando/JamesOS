#ifndef FM1_PATTERN_CODEC_SOURCE_H
#define FM1_PATTERN_CODEC_SOURCE_H
#include <stddef.h>
#include <stdint.h>
typedef int (*fm1_codec_source_read)(void *,uint32_t,void *,uint32_t);
/* Reads an immutable source twice, with bounded scratch. Output is disposable
 * on every error; FULL does not write it. Caller serializes source access.
 * This is not yet a target-qualified real-time or flash operation. */
int fm1_codec_source_encode(fm1_codec_source_read,void *,uint32_t,uint8_t *,size_t,size_t *);
/* Immutable source, private disposable output. Count the entire stream
 * even on FULL, never write beyond cap. Discard output on every error. */
int fm1_codec_source_stage(fm1_codec_source_read, void *, uint32_t, uint8_t *, size_t, size_t *);
/* For private fixed-pair staging only. Try the canonical stream first.
 * On FULL, reread the same immutable source once with a deeper PSC3 search.
 * Discard output on every error, including FULL. */
int fm1_codec_source_fit(fm1_codec_source_read, void *, uint32_t, uint8_t *, size_t, size_t *);
#endif
