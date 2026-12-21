#include "pattern_codec_source.h"
#include "pattern_storage_codec.h"
#include "pattern_codec_pass.h"
#include <string.h>

#define CACHESIZE 2048u
/* Each partial read of an active pattern runs its entire inner encoder.
 * Refill a quarter of the ring at once. Leave space for the 1 KiB match
 * window and lookahead, including a retry probing the next token. */
#define SOURCE_BLOCK 512u
_Static_assert(CACHESIZE % SOURCE_BLOCK == 0 && CACHESIZE >= SOURCE_BLOCK + 1024u + 64u,
               "source ring must retain the match window across refills");
typedef struct {
    fm1_codec_bytes bytes;
    fm1_codec_source_read read;
    void *ctx;
    uint32_t size, end;
    uint8_t data[CACHESIZE];
} cache;
static uint8_t get(fm1_codec_bytes *b, uint32_t i) {
    cache *c = (cache *)b;
    uint32_t n;
    if (i >= c->size) {
        b->error = 1;
        return 0;
    }
    while (i >= c->end) {
        n = c->size - c->end;
        if (n > SOURCE_BLOCK)
            n = SOURCE_BLOCK;
        if (c->read(c->ctx, c->end, c->data + (c->end % CACHESIZE), n)) {
            b->error = 1;
            return 0;
        }
        c->end += n;
    }
    if (c->end - i > CACHESIZE) {
        b->error = 1;
        return 0;
    }
    return c->data[i % CACHESIZE];
}
/* The encoder pass itself is shared with the in-memory encoders
 * (fm1_codec_encode_pass, pattern_storage_codec.c); this wrapper only supplies
 * the bounded read cache. */
static int pass(fm1_codec_source_read read, void *ctx, uint32_t n, uint8_t *out, size_t cap,
                size_t *written, int retry) {
    cache a;
    size_t pos;
    a.bytes.mem = 0;
    a.bytes.get = get;
    a.bytes.error = 0;
    a.read = read;
    a.ctx = ctx;
    a.size = n;
    a.end = 0;
    pos = retry ? fm1_codec_retry_pass(&a.bytes, n, out, cap)
                : fm1_codec_encode_pass(&a.bytes, n, out, 0, cap);
    if (a.bytes.error)
        return FM1_CODEC_INVALID;
    *written = pos;
    return FM1_CODEC_OK;
}
int fm1_codec_source_stage(fm1_codec_source_read read, void *ctx, uint32_t n, uint8_t *out,
                           size_t cap, size_t *written) {
    if (!read || !written || (!out && cap) || n > 84480u ||
        pass(read, ctx, n, out, cap, written, 0) != FM1_CODEC_OK)
        return FM1_CODEC_INVALID;
    return *written > cap ? FM1_CODEC_FULL : FM1_CODEC_OK;
}
int fm1_codec_source_fit(fm1_codec_source_read read, void *ctx, uint32_t n, uint8_t *out,
                         size_t cap, size_t *written) {
    int rc = fm1_codec_source_stage(read, ctx, n, out, cap, written);
    if (rc != FM1_CODEC_FULL)
        return rc;
    if (pass(read, ctx, n, out, cap, written, 1) != FM1_CODEC_OK)
        return FM1_CODEC_INVALID;
    return *written > cap ? FM1_CODEC_FULL : FM1_CODEC_OK;
}
int fm1_codec_source_encode(fm1_codec_source_read read, void *ctx, uint32_t n, uint8_t *out,
                            size_t cap, size_t *written) {
    size_t need, actual;
    if (!read || !written || (!out && cap) || n > 84480u)
        return FM1_CODEC_INVALID;
    if (pass(read, ctx, n, 0, 0, &need, 0) != FM1_CODEC_OK)
        return FM1_CODEC_INVALID;
    *written = need;
    if (need > cap)
        return FM1_CODEC_FULL;
    if (pass(read, ctx, n, out, cap, &actual, 0) != FM1_CODEC_OK || actual != need)
        return FM1_CODEC_INVALID;
    return FM1_CODEC_OK;
}
