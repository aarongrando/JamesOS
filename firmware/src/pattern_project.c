/* SPDX-License-Identifier: GPL-3.0-only */
#include "pattern_project.h"
#include "pattern_crc.h"
#include "pattern_codec_pass.h"
#include "pattern_overlap.h"
#include "pattern_storage_codec.h"
#include <string.h>
#include <limits.h>
_Static_assert(CHAR_BIT == 8 && sizeof(uint16_t) == 2 && sizeof(uint32_t) == 4 &&
                   INT8_MIN == -128 && INT8_MAX == 127,
               "canonical integer representation");
_Static_assert(BR_PARTS == 4 && BR_STEPS == 64 && BR_SYNTH_PARTS == 3 && BR_DRUM_LANES == 4,
               "canonical pattern dimensions");
/* In-place canonicalization is admitted only on little-endian systems with
 * this proven contiguous layout. On target, in-place serialization is an
 * identity; host builds retain the explicit reference implementation. */
_Static_assert(FM1_PROJECT_RECORD_MAX <= UINT16_MAX, "source record length");
_Static_assert(sizeof(br_pattern_snapshot) == FM1_PROJECT_PATTERN_BYTES, "snapshot size");
_Static_assert(offsetof(br_pattern_snapshot, length) == 1024, "length offset");
_Static_assert(offsetof(br_pattern_snapshot, division) == 1040, "division offset");
_Static_assert(offsetof(br_pattern_snapshot, synth_length) == 1056, "synth length offset");
_Static_assert(offsetof(br_pattern_snapshot, synth_condition) == 1440, "synth condition offset");
_Static_assert(offsetof(br_pattern_snapshot, synth_note) == 1632, "synth note offset");
_Static_assert(offsetof(br_pattern_snapshot, synth_velocity) == 1824, "synth velocity offset");
_Static_assert(offsetof(br_pattern_snapshot, synth_micro) == 2016, "synth micro offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_length) == 2208, "kit length offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_condition) == 2720, "kit condition offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_velocity) == 2976, "kit velocity offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_retrig) == 3232, "kit retrig offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_note) == 3488, "kit note offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_pitch) == 3744, "kit pitch offset");
_Static_assert(offsetof(br_pattern_snapshot, kit_micro) == 4000, "kit micro offset");
static int little_endian(void) {
    const uint16_t one = 1;
    return *(const uint8_t *)&one == 1;
}

/* Version 7: header (magic, version, header length, total length, CRC, used
 * mask, active slot, 0, session length, 0, 0), the session record, the
 * 272-byte song arrangement (fm1_arr_pack), then one
 * independently compressed canonical LE snapshot per used slot. CRC32 covers
 * the complete envelope with the CRC field zero. The session is checked by the
 * caller's validator. Version 6 carries only the arrangement's first 80 bytes
 * (no per-block settings); version 5 (no arrangement at all) reads with
 * an empty arrangement; version 4 (v16 session) and older are rejected and
 * noted in fm1_project_old_format_seen. */
enum {
    HDR = FM1_PROJECT_HEADER_BYTES,
    CRC_POS = 12,
    PATTERN_VERSION = FM1_PROJECT_ENVELOPE_VERSION,
    SLEN_POS = 20,
    ARR = HDR + FM1_PROJECT_SESSION,
    BODY = ARR + FM1_PROJECT_ARRANGEMENT,
    BODY6 = ARR + FM1_SONG_RECORD_V6_BYTES
};
/* The compact envelope requires the five canonical JSES sections in order.
 * The regular session validator runs on the complete reconstructed record.
 * Compare against every omitted byte when explicitly converting to v8. */
enum {
    COMPACT_SESSION = FM1_V8_SESSION_PREFIX,
    COMPACT_ARR = HDR + COMPACT_SESSION,
    COMPACT_BODY = COMPACT_ARR + FM1_PROJECT_ARRANGEMENT
};
_Static_assert(FM1_PROJECT_SESSION == COMPACT_SESSION + 3008, "JSES pattern layout");
static int compact_header(const uint8_t *session) {
    static const uint16_t lengths[] = {20, 32, 448, 44, 3008};
    unsigned at = 12;
    if (memcmp(session, "JSES", 4) || session[4] < 17u || session[4] > 23u || session[5] ||
        session[6] != 12u || session[7] != 5u || session[8] || session[9] != 14u ||
        session[10] || session[11])
        return 0;
    for (unsigned i = 0; i < 5; i++) {
        if (session[at] != i + 1u || session[at + 1] != 1u ||
            (session[at + 2] | (session[at + 3] << 8)) != lengths[i])
            return 0;
        at += 4 + lengths[i];
    }
    return 1;
}
/* The active snapshot can be contiguous (v8) or split at byte 3584
 * (QuickSave). No serialized field crosses the split. kit_note straddles
 * it but lives only in the canonical pattern, never in JSES. */
#define OFFSET(field) offsetof(br_pattern_snapshot, field)
#define FIELD(field) { OFFSET(field), sizeof(((br_pattern_snapshot *)0)->field) }
static const struct { uint16_t offset, bytes; } pattern_blocks[] = {
    {0, 384}, {OFFSET(step[3]), 128}, FIELD(synth_length), FIELD(synth_condition),
    FIELD(synth_note), FIELD(synth_velocity), FIELD(kit_length), FIELD(kit_condition),
    FIELD(kit_velocity), FIELD(kit_pitch), FIELD(kit_retrig)
};
#undef FIELD
_Static_assert(sizeof pattern_blocks / sizeof *pattern_blocks == FM1_PROJECT_PATTERN_BLOCKS &&
               FM1_PROJECT_SESSION == 3584, "split snapshot layout");

/* Return the number of serialized bytes, or zero for a comparison failure.
 * memcpy loads preserve native snapshot byte order without aliasing or
 * alignment assumptions. The wire words are always little endian. */
static unsigned emit_pattern_block(const uint8_t *head, const uint8_t *tail, unsigned block,
                                   uint8_t *dst, const uint8_t *match) {
    unsigned off = pattern_blocks[block].offset, n = pattern_blocks[block].bytes;
    const uint8_t *src = off < FM1_PROJECT_SESSION ? head + off : tail + (off - FM1_PROJECT_SESSION);
    const uint8_t *micro = NULL;
    if (block == 2)
        micro = head + OFFSET(synth_micro);
    else if (block == 6)
        micro = tail + (OFFSET(kit_micro) - FM1_PROJECT_SESSION);
    else if (block > 1) {
        if (match && memcmp(match, src, n)) return 0;
        if (dst) memcpy(dst, src, n);
        return n;
    }
    for (unsigned i = 0; i < n; i += 2) {
        unsigned value;
        if (micro) {
            uint16_t length;
            memcpy(&length, src + i, sizeof length);
            value = (length & 2047u) | ((micro[i / 2] & 31u) << 11);
        } else {
            uint32_t x;
            memcpy(&x, src + 2 * i, sizeof x);
            value = block ? BR_STEP_HIT(x) | (BR_STEP_ACC(x) << 8) :
                    (x & BR_STEP_ON ? 1u + BR_STEP_NOTE(x) : 0u) |
                    (BR_STEP_VEL(x) << 8) | (x & BR_STEP_TIE ? 32768u : 0u);
        }
        if (match && (match[i] != (uint8_t)value || match[i + 1] != (uint8_t)(value >> 8)))
            return 0;
        if (dst) {
            dst[i] = (uint8_t)value;
            dst[i + 1] = (uint8_t)(value >> 8);
        }
    }
    return n;
}
#undef OFFSET

static int compact_tail(const br_pattern_snapshot *s, uint8_t *dst, const uint8_t *match) {
    const uint8_t *p = (const uint8_t *)s;
    unsigned at = COMPACT_SESSION;
    for (unsigned i = 0; i < FM1_PROJECT_PATTERN_BLOCKS; ++i) {
        unsigned bytes = emit_pattern_block(p, p + FM1_PROJECT_SESSION, i,
                                             dst ? dst + at : NULL, match ? match + at : NULL);
        if (!bytes) return 0;
        at += bytes;
    }
    return at == FM1_PROJECT_SESSION;
}

uint8_t *fm1_project_pattern_block(const uint8_t *head, const uint8_t *tail,
                                   unsigned block, uint8_t session[FM1_PROJECT_SESSION]) {
    if (!head || !tail || !session || block >= FM1_PROJECT_PATTERN_BLOCKS) return 0;
    unsigned at = COMPACT_SESSION;
    for (unsigned i = 0; i < block; ++i) at += pattern_blocks[i].bytes;
    return emit_pattern_block(head, tail, block, session + at, NULL) ? session + at : NULL;
}

int fm1_project_pattern_pack(const br_pattern_snapshot *s, uint8_t session[FM1_PROJECT_SESSION]) {
    return s && session && compact_tail(s, session, NULL);
}

volatile unsigned fm1_project_old_format_seen;
/* An "FMP1" header older than version 5: an old project, not damage. Returns
 * where the pattern records start (version 5 has no arrangement), 0 if invalid. */
static uint32_t head_ok(const uint8_t *h) {
    if (memcmp(h, "FMP1", 4) || h[5])
        return 0;
    if (h[4] < PATTERN_VERSION - 2u) {
        fm1_project_old_format_seen = 1u;
        return 0;
    }
    if (h[6] != HDR || h[7] || h[22] || h[23])
        return 0;
    unsigned session = h[SLEN_POS] | h[SLEN_POS + 1] << 8;
    if (h[4] == FM1_PROJECT_COMPACT_VERSION)
        return session == COMPACT_SESSION ? COMPACT_BODY : 0;
    if (h[4] > PATTERN_VERSION || session != FM1_PROJECT_SESSION)
        return 0;
    return h[4] == PATTERN_VERSION ? BODY : h[4] == PATTERN_VERSION - 1u ? BODY6 : ARR;
}
static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}
static uint16_t get16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t get32(const uint8_t *p) {
    return get16(p) | ((uint32_t)get16(p + 2) << 16);
}
static uint32_t crc(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    size_t i;
    unsigned j;
    for (i = 0; i < n; i++) {
        c ^= (i >= CRC_POS && i < CRC_POS + 4) ? 0 : p[i];
        for (j = 0; j < 8; j++)
            c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static int pattern_state_valid(const fm1_pattern_song *s, uint16_t used, uint8_t active) {
    return s && s->used == used && s->active == active && active < FM1_PATTERN_COUNT &&
           (used & (1u << active)) && !(used & ~2047u);
}
/* Host reference serializes each field; target admits only the proven in-place layout. */
static int pattern(br_pattern_snapshot *s, uint8_t *buf, int read) {
    unsigned p, i, l;
#if (defined(FM1_DEVICE) && FM1_DEVICE) || defined(FM1_PROJECT_INPLACE_IDENTITY_TEST)
    if (!little_endian() || buf != (uint8_t *)s)
        return 0;
    (void)read;
#else
    size_t n = 0;
#define U8(x)                                                                                      \
    do {                                                                                           \
        if (read)                                                                                  \
            (x) = buf[n];                                                                          \
        else                                                                                       \
            buf[n] = (uint8_t)(x);                                                                 \
        n++;                                                                                       \
    } while (0)
#define I8(x)                                                                                      \
    do {                                                                                           \
        if (read)                                                                                  \
            (x) = (int8_t)buf[n];                                                                  \
        else                                                                                       \
            buf[n] = (uint8_t)(x);                                                                 \
        n++;                                                                                       \
    } while (0)
#define U16(x)                                                                                     \
    do {                                                                                           \
        if (read)                                                                                  \
            (x) = get16(buf + n);                                                                  \
        else                                                                                       \
            put16(buf + n, (x));                                                                   \
        n += 2;                                                                                    \
    } while (0)
#define U32(x)                                                                                     \
    do {                                                                                           \
        if (read)                                                                                  \
            (x) = get32(buf + n);                                                                  \
        else                                                                                       \
            put32(buf + n, (x));                                                                   \
        n += 4;                                                                                    \
    } while (0)
    for (p = 0; p < 4; p++)
        for (i = 0; i < 64; i++)
            U32(s->step[p][i]);
    for (p = 0; p < 4; p++)
        U32(s->length[p]);
    for (p = 0; p < 4; p++)
        U32(s->division[p]);
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            U16(s->synth_length[p][i]);
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            U8(s->synth_condition[p][i]);
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            U8(s->synth_note[p][i]);
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            U8(s->synth_velocity[p][i]);
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            I8(s->synth_micro[p][i]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U16(s->kit_length[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U8(s->kit_condition[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U8(s->kit_velocity[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U8(s->kit_retrig[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U8(s->kit_note[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            U8(s->kit_pitch[i][l]);
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            I8(s->kit_micro[i][l]);
#undef U8
#undef I8
#undef U16
#undef U32
    if (n != FM1_PROJECT_PATTERN_BYTES)
        return 0;
#endif
    for (p = 0; p < 4; p++)
        if (!s->length[p] || s->length[p] > 64 || s->division[p] > 2)
            return 0;
    for (p = 0; p < 3; p++)
        for (i = 0; i < 64; i++)
            if (s->synth_length[p][i] > BR_STEP_LENGTH_MAX ||
                s->synth_condition[p][i] >= BR_STEP_COND_COUNT ||
                (s->synth_note[p][i] != 255 && s->synth_note[p][i] > 127) ||
                (s->synth_velocity[p][i] != 255 && s->synth_velocity[p][i] > 127) ||
                s->synth_micro[p][i] < -16 || s->synth_micro[p][i] > 15)
                return 0;
    for (i = 0; i < 64; i++)
        for (l = 0; l < 4; l++)
            if (s->kit_length[i][l] > BR_STEP_LENGTH_MAX ||
                s->kit_condition[i][l] >= BR_STEP_COND_COUNT || s->kit_velocity[i][l] > 127 ||
                (s->kit_pitch[i][l] != 255 &&
                 (s->kit_pitch[i][l] < 36 || s->kit_pitch[i][l] > 84)) ||
                s->kit_micro[i][l] < -16 || s->kit_micro[i][l] > 15)
                return 0;
    return 1;
}
int fm1_project_encode(const uint8_t *session, const br_pattern_bank *b,
                       const br_pattern_snapshot *live, const fm1_pattern_song *song,
                       fm1_project_session_valid valid, void *ctx, fm1_project_work *w,
                       uint8_t *out, size_t cap, size_t *written) {
    size_t pos, n, need[11] = {0};
    unsigned i, pass;
    if (!little_endian() || !session || !b || !live || !song || !valid || !w || !w->pattern ||
        !w->session || !w->compressed || !w->compressed_capacity || !out || !written ||
        !valid(session, FM1_PROJECT_SESSION, ctx) || !pattern_state_valid(song, b->used, b->active))
        return FM1_PROJECT_INVALID;
    /* First pass validates every record and sizes the complete output. Inputs
  * must remain immutable until pass two completes. A failed output is scratch. */
    for (pass = 0; pass < 2; pass++) {
        pos = BODY;
        if (pass) {
            memset(out, 0, HDR);
            memcpy(out, "FMP1", 4);
            put16(out + 4, PATTERN_VERSION);
            put16(out + 6, HDR);
            put16(out + 16, b->used);
            out[18] = b->active;
            put16(out + SLEN_POS, FM1_PROJECT_SESSION);
            memcpy(out + HDR, session, FM1_PROJECT_SESSION);
            fm1_arr_pack(song, out + ARR);
        }
        for (i = 0; i < 11; i++)
            if (b->used & (1u << i)) {
                if (br_pattern_bank_copy(b, i, live, w->pattern) != BR_BANK_OK ||
                    !pattern(w->pattern, (uint8_t *)w->pattern, 0))
                    return FM1_PROJECT_INVALID;
                if (fm1_pattern_codec_encode((uint8_t *)w->pattern, sizeof *w->pattern,
                                             w->compressed, w->compressed_capacity,
                                             &n) != FM1_CODEC_OK ||
                    pos > FM1_PROJECT_MAX - 5 || n > FM1_PROJECT_MAX - pos - 5)
                    return FM1_PROJECT_FULL;
                if (pass) {
                    if (n != need[i])
                        return FM1_PROJECT_INVALID;
                    out[pos] = (uint8_t)i;
                    put32(out + pos + 1, (uint32_t)n);
                    memcpy(out + pos + 5, w->compressed, n);
                } else
                    need[i] = n;
                pos += 5 + n;
            }
        if (!pass) {
            *written = pos;
            if (pos > cap)
                return FM1_PROJECT_FULL;
        }
    }
    put32(out + 8, (uint32_t)pos);
    put32(out + CRC_POS, crc(out, pos));
    return FM1_PROJECT_OK;
}
/* The streaming decoder bounds every read by the supplied envelope length.
 * Share its stricter PSC3 checks for v8. Older memory inputs allow PSC1/2. */
static int memory_read(void *ctx, uint32_t offset, void *dst, uint32_t len) {
    memcpy(dst, (const uint8_t *)ctx + offset, len);
    return 0;
}
int fm1_project_decode(const uint8_t *in, size_t len, fm1_project_session_valid valid, void *ctx,
                       fm1_project_work *w, uint8_t *session, br_pattern_bank *bank, uint8_t *arena,
                       size_t capacity, br_pattern_snapshot *live, fm1_pattern_song *song) {
    if (in && len >= HDR && len <= FM1_PROJECT_MAX && in[4] == FM1_PROJECT_COMPACT_VERSION)
        return fm1_project_decode_stream(memory_read, (void *)in, (uint32_t)len, valid, ctx, w,
                                         session, bank, arena, capacity, live, song);
    size_t pos, n, active_pos = 0, active_len = 0;
    uint16_t used, seen = 0;
    uint8_t active;
    if (!little_endian() || !in || !valid || !w || !w->pattern || !w->session || !w->compressed ||
        !w->compressed_capacity || !session || !bank || !arena || !live || !song || len < HDR ||
        !(pos = head_ok(in)) || len < pos || len > FM1_PROJECT_MAX || get32(in + 8) != len ||
        get32(in + 12) != crc(in, len) || !valid(in + HDR, FM1_PROJECT_SESSION, ctx))
        return FM1_PROJECT_INVALID;
    used = get16(in + 16);
    active = in[18];
    fm1_pattern_song_init(&w->song);
    w->song.used = used;
    w->song.active = active;
    if (in[19] || (pos == BODY && (len < BODY || !fm1_arr_unpack(&w->song, in + ARR))) ||
        (pos == BODY6 && !fm1_arr_unpack_v6(&w->song, in + ARR)))
        return FM1_PROJECT_INVALID;
    if (!pattern_state_valid(&w->song, used, active))
        return FM1_PROJECT_INVALID;
    if (!w->arena || !w->arena_capacity ||
        br_pattern_bank_init(&w->bank, w->arena, w->arena_capacity) != BR_BANK_OK)
        return FM1_PROJECT_INVALID;
    w->bank.used = (uint16_t)(1u << active);
    w->bank.active = active;
    while (pos < len) {
        unsigned slot;
        if (len - pos < 5)
            return FM1_PROJECT_INVALID;
        slot = in[pos++];
        n = get32(in + pos);
        pos += 4;
        if (slot >= 11 || !(used & (1u << slot)) || (seen & (1u << slot)) || n > len - pos ||
            fm1_pattern_codec_decode(in + pos, n, (uint8_t *)w->pattern, sizeof *w->pattern) !=
                FM1_CODEC_OK ||
            !pattern(w->pattern, (uint8_t *)w->pattern, 1))
            return FM1_PROJECT_INVALID;
        seen |= (uint16_t)(1u << slot);
        pos += n;
        if (slot == active) {
            active_pos = pos - n;
            active_len = n;
        } else if (br_pattern_bank_paste(&w->bank, slot, live, w->pattern, w->compressed,
                                         w->compressed_capacity) != BR_BANK_OK)
            return FM1_PROJECT_FULL;
    }
    if (seen != used)
        return FM1_PROJECT_INVALID;
    if (w->bank.size > capacity)
        return FM1_PROJECT_FULL;
    if (fm1_pattern_codec_decode(in + active_pos, active_len, (uint8_t *)w->pattern,
                                 sizeof *w->pattern) != FM1_CODEC_OK ||
        !pattern(w->pattern, (uint8_t *)w->pattern, 1))
        return FM1_PROJECT_INVALID;
    memcpy(session, in + HDR, FM1_PROJECT_SESSION);
    if (arena != w->arena)
        memcpy(arena, w->arena, w->bank.size);
    *bank = w->bank;
    bank->arena = arena;
    bank->capacity = capacity;
    *live = *w->pattern;
    *song = w->song;
    w->decoded_version = in[4];
    return FM1_PROJECT_OK;
}
/* A source owns immutable inputs. Once the size is known, one bounded
 * pass can emit any slice and check the size again. The scratch output
 * is disposable on failure, unlike the general-purpose codec API. */
static size_t source_slice(fm1_project_work *w, uint32_t offset, uint8_t *dst, uint32_t len) {
    fm1_codec_bytes in = {(const uint8_t *)w->pattern, 0, 0};
    return fm1_codec_encode_pass(&in, sizeof *w->pattern, dst, offset, len);
}
static int source_pattern(fm1_project_source *s, unsigned slot) {
    if ((!(slot == s->bank->active && s->live == s->work->pattern) &&
         br_pattern_bank_copy(s->bank, slot, s->live, s->work->pattern) != BR_BANK_OK) ||
        !pattern(s->work->pattern, (uint8_t *)s->work->pattern, 0))
        return -1;
    return 0;
}
int fm1_project_source_read(void *ctx, uint32_t offset, void *dst, uint32_t len) {
    fm1_project_source *s = ctx;
    uint8_t *out = dst;
    uint32_t count;
    unsigned i;
    if (!s || (!dst && len) || offset > s->total || len > s->total - offset)
        return -1;
    if (len && (fm1_mem_overlap(dst, len, s->work->pattern, sizeof *s->work->pattern) ||
                fm1_mem_overlap(dst, len, s->bank->arena, s->bank->capacity)))
        return -1;
    uint32_t arr = s->header[4] == FM1_PROJECT_COMPACT_VERSION ? COMPACT_ARR : ARR;
    uint32_t body = arr + FM1_PROJECT_ARRANGEMENT;
    while (len) {
        if (offset < HDR) {
            count = HDR - offset;
            if (count > len)
                count = len;
            memcpy(out, s->header + offset, count);
        } else if (offset < arr) {
            count = arr - offset;
            if (count > len)
                count = len;
            memcpy(out, s->session + (offset - HDR), count);
        } else if (offset < body) {
            count = body - offset;
            if (count > len)
                count = len;
            memcpy(out, s->arrangement + (offset - arr), count);
        } else {
            uint32_t relative;
            uint8_t rec[5];
            for (i = 0; i < 11; i++)
                if (s->length[i] && offset >= s->offset[i] &&
                    offset < s->offset[i] + 5 + s->length[i])
                    break;
            if (i == 11)
                return -1;
            relative = offset - s->offset[i];
            if (relative < 5) {
                rec[0] = (uint8_t)i;
                put32(rec + 1, s->length[i]);
                count = 5 - relative;
                if (count > len)
                    count = len;
                memcpy(out, rec + relative, count);
            } else {
                relative -= 5;
                count = s->length[i] - relative;
                if (count > len)
                    count = len;
                if (s->direct & (1u << i)) {
                    const br_pattern_bank *b = s->bank;
                    memcpy(out, b->arena + b->offset[i] + relative, count);
                } else if (source_pattern(s, i) ||
                           source_slice(s->work, relative, out, count) != s->length[i])
                    return -1;
            }
        }
        out += count;
        offset += count;
        len -= count;
    }
    return 0;
}
int fm1_project_source_init(fm1_project_source *s, const uint8_t *session, const br_pattern_bank *b,
                            const br_pattern_snapshot *live, const fm1_pattern_song *song,
                            fm1_project_session_valid valid, void *ctx, fm1_project_work *w) {
    return fm1_project_source_init_version(s, session, b, live, song, valid, ctx, w,
                                           PATTERN_VERSION);
}
int fm1_project_source_init_version(fm1_project_source *s, const uint8_t *session,
                                    const br_pattern_bank *b, const br_pattern_snapshot *live,
                                    const fm1_pattern_song *song, fm1_project_session_valid valid,
                                    void *ctx, fm1_project_work *w, unsigned version) {
    uint8_t temp[256];
    return fm1_project_source_init_buffered(s, session, b, live, song, valid, ctx, w, version,
                                            temp, sizeof temp);
}
int fm1_project_source_init_buffered(fm1_project_source *s, const uint8_t *session,
                                    const br_pattern_bank *b, const br_pattern_snapshot *live,
                                    const fm1_pattern_song *song, fm1_project_session_valid valid,
                                    void *ctx, fm1_project_work *w, unsigned version,
                                    uint8_t *temp, size_t capacity) {
    uint32_t pos = BODY, c = ~0u;
    unsigned i;
    size_t n;
    if (!temp || capacity < 5u)
        return FM1_PROJECT_INVALID;
    if (!little_endian() || !s || !session || !b || !live || !song || !valid || !w || !w->pattern ||
        !w->session || !valid(session, FM1_PROJECT_SESSION, ctx) ||
        !pattern_state_valid(song, b->used, b->active) ||
        (live == w->pattern && b->used != (uint16_t)(1u << b->active)))
        return FM1_PROJECT_INVALID;
    if (version == FM1_PROJECT_COMPACT_VERSION) {
        if (!FM1_PROJECT_CAN_WRITE_COMPACT || !compact_header(session) ||
            !compact_tail(live, NULL, session))
            return FM1_PROJECT_INVALID;
        pos = COMPACT_BODY;
    } else if (version != PATTERN_VERSION)
        return FM1_PROJECT_INVALID;
    uint32_t session_length = pos - HDR - FM1_PROJECT_ARRANGEMENT;
    memset(s, 0, sizeof *s);
    fm1_arr_pack(song, s->arrangement);
    s->session = session;
    s->bank = b;
    s->live = live;
    s->work = w;
    memcpy(s->header, "FMP1", 4);
    put16(s->header + 4, (uint16_t)version);
    put16(s->header + 6, HDR);
    put16(s->header + 16, b->used);
    s->header[18] = b->active;
    put16(s->header + SLEN_POS, (uint16_t)session_length);
    for (i = 0; i < 11; i++)
        if (b->used & (1u << i)) {
            if (source_pattern(s, i))
                return FM1_PROJECT_INVALID;
            n = source_slice(w, 0, 0, 0);
            if (n > FM1_PROJECT_RECORD_MAX || pos > FM1_PROJECT_MAX - 5 ||
                n > FM1_PROJECT_MAX - pos - 5)
                return FM1_PROJECT_FULL;
            s->offset[i] = pos;
            s->length[i] = (uint16_t)n;
            pos += 5 + (uint32_t)n;
        }
    s->total = pos;
    put32(s->header + 8, pos);
    c = fm1_crc_extend(c, s->header, HDR);
    c = fm1_crc_extend(c, session, session_length);
    c = fm1_crc_extend(c, s->arrangement, FM1_PROJECT_ARRANGEMENT);
    for (i = 0; i < 11; i++)
        if (s->length[i]) {
            /* Bank data can be valid yet use a different encoding. Compare
             * every byte while forming the envelope CRC before reusing it
             * for the outer encoder's repeated reads. */
            int direct = i != b->active && s->length[i] == b->length[i];
            temp[0] = (uint8_t)i;
            put32(temp + 1, s->length[i]);
            if (source_pattern(s, i))
                return FM1_PROJECT_INVALID;
            c = fm1_crc_extend(c, temp, 5);
            for (pos = 0; pos < s->length[i];) {
                uint32_t part = s->length[i] - pos;
                if (part > capacity)
                    part = (uint32_t)capacity;
                if (source_slice(w, pos, temp, part) != s->length[i])
                    return FM1_PROJECT_INVALID;
                if (direct && memcmp(temp, b->arena + b->offset[i] + pos, part))
                    direct = 0;
                c = fm1_crc_extend(c, temp, part);
                pos += part;
            }
            if (direct)
                s->direct |= (uint16_t)(1u << i);
        }
    put32(s->header + CRC_POS, ~c);
    return FM1_PROJECT_OK;
}
size_t fm1_project_source_inactive_size(const fm1_project_source *s) {
    const br_pattern_bank *b = s->bank;
    size_t total = 0;
    for (unsigned i = 0; i < FM1_PATTERN_COUNT; ++i) {
        if (!s->length[i] || i == b->active)
            continue;
        /* A shared input produces identical canonical bytes, even if the
         * source had to re-encode a noncanonical record. Count wire lengths,
         * since they can differ from the original compressed lengths. */
        unsigned j;
        for (j = 0; j < i; ++j)
            if (j != b->active && s->length[j] == s->length[i] && b->offset[j] == b->offset[i])
                break;
        if (j == i)
            total += s->length[i];
    }
    return total;
}
/* The memory codec also accepts legacy records. Streams require PSC3.
 * If the record did not fit in staging, validate it directly from the stream. */
static int stream_pattern(fm1_project_work *w, fm1_project_read_fn read, void *ctx, uint32_t pos,
                          uint32_t n, const uint8_t *data) {
    uint8_t *dst = (uint8_t *)w->pattern;
    if (data) {
        if (data[3] != 3 ||
            fm1_pattern_codec_decode(data, n, dst, sizeof *w->pattern) != FM1_CODEC_OK)
            return 0;
    } else if (fm1_pattern_codec_decode_stream(read, ctx, pos, n, dst, sizeof *w->pattern) !=
               FM1_CODEC_OK)
        return 0;
    return pattern(w->pattern, dst, 1);
}
/* A repeated record can fit even when there is no space left to stage it.
 * Compare such records in bounded chunks using the old arrangement scratch.
 * Each candidate refers to a previously validated, immutable record. */
static int stage_record(fm1_project_work *w, fm1_project_read_fn read, void *ctx, uint32_t pos,
                        uint32_t n, unsigned slot, uint8_t *temp) {
    br_pattern_bank *b = &w->bank;
    uint8_t *data = n <= b->capacity - b->size ? b->arena + b->size : NULL;
    unsigned matches = 0;
    for (unsigned i = 0; i < FM1_PATTERN_COUNT; ++i)
        if (b->length[i] == n)
            matches |= 1u << i;
    /* Usually one read directly into the arena. At capacity compare every
     * remaining candidate on each chunk so we never rewind per candidate. */
    for (uint32_t k = 0; k < n && (data || matches);) {
        uint8_t *part = data ? data + k : temp;
        uint32_t count = n - k;
        if (!data && count > FM1_PROJECT_ARRANGEMENT)
            count = FM1_PROJECT_ARRANGEMENT;
        if (read(ctx, pos + k, part, count))
            return FM1_PROJECT_INVALID;
        for (unsigned i = 0; i < FM1_PATTERN_COUNT; ++i)
            if ((matches & (1u << i)) && memcmp(b->arena + b->offset[i] + k, part, count))
                matches &= ~(1u << i);
        k += count;
    }
    if (matches)
        for (unsigned i = 0; i < FM1_PATTERN_COUNT; ++i)
            if (matches & (1u << i)) {
                data = b->arena + b->offset[i];
                break;
            }
    /* Check the exact bytes before publishing an offset. Invalid records
     * still take precedence over FULL, including on the fallback path. */
    if (!stream_pattern(w, read, ctx, pos, n, data))
        return FM1_PROJECT_INVALID;
    if (!data)
        return FM1_PROJECT_FULL;
    b->offset[slot] = (size_t)(data - b->arena);
    b->length[slot] = n;
    if (b->offset[slot] == b->size)
        b->size += n;
    b->used |= (uint16_t)(1u << slot);
    return FM1_PROJECT_OK;
}
int fm1_project_decode_stream(fm1_project_read_fn read, void *ctx, uint32_t len,
                              fm1_project_session_valid valid, void *vctx, fm1_project_work *w,
                              uint8_t *session, br_pattern_bank *bank, uint8_t *arena,
                              size_t capacity, br_pattern_snapshot *live, fm1_pattern_song *song) {
    uint8_t head[HDR], record[5], temp[FM1_PROJECT_ARRANGEMENT];
    uint8_t *active_data = NULL;
    int full = 0;
    uint32_t pos, body, c = ~0u, stored, active_pos = 0, active_len = 0, n;
    uint16_t used, seen = 0;
    uint8_t active;
    if (!little_endian() || !read || !valid || !w || !w->pattern || !w->session || !session ||
        !bank || !arena || !live || !song || len < HDR || read(ctx, 0, head, HDR))
        return FM1_PROJECT_INVALID;
    body = head_ok(head);
    if (!body || len < body || len > FM1_PROJECT_MAX || get32(head + 8) != len)
        return FM1_PROJECT_INVALID;
    int compact = body == COMPACT_BODY;
    uint32_t arr = compact ? COMPACT_ARR : ARR;
    stored = get32(head + CRC_POS);
    put32(head + CRC_POS, 0);
    c = fm1_crc_extend(c, head, HDR);
    for (pos = HDR; pos < len;) {
        n = len - pos;
        if (n > sizeof temp)
            n = sizeof temp;
        if (read(ctx, pos, temp, n))
            return FM1_PROJECT_INVALID;
        c = fm1_crc_extend(c, temp, n);
        pos += n;
    }
    if ((~c) != stored || read(ctx, HDR, w->session, arr - HDR) ||
        (compact ? !compact_header(w->session) : !valid(w->session, FM1_PROJECT_SESSION, vctx)))
        return FM1_PROJECT_INVALID;
    used = get16(head + 16);
    active = head[18];
    fm1_pattern_song_init(&w->song);
    w->song.used = used;
    w->song.active = active;
    if (head[19] || ((compact || body == BODY) && (read(ctx, arr, temp, FM1_PROJECT_ARRANGEMENT) ||
                                      !fm1_arr_unpack(&w->song, temp))) ||
        (body == BODY6 && (read(ctx, ARR, temp, FM1_SONG_RECORD_V6_BYTES) ||
                           !fm1_arr_unpack_v6(&w->song, temp))))
        return FM1_PROJECT_INVALID;
    if (!pattern_state_valid(&w->song, used, active) || !w->arena || !w->arena_capacity ||
        br_pattern_bank_init(&w->bank, w->arena, w->arena_capacity) != BR_BANK_OK)
        return FM1_PROJECT_INVALID;
    w->bank.used = (uint16_t)(1u << active);
    w->bank.active = active;
    pos = body;
    while (pos < len) {
        unsigned slot;
        if (len - pos < 5 || read(ctx, pos, record, 5))
            return FM1_PROJECT_INVALID;
        slot = record[0];
        n = get32(record + 1);
        pos += 5;
        if (slot >= 11 || !(used & (1u << slot)) || (seen & (1u << slot)) || n > len - pos ||
            n < 12u || n > FM1_PROJECT_RECORD_MAX)
            return FM1_PROJECT_INVALID;
        seen |= (uint16_t)(1u << slot);
        if (slot == active) {
            /* Decode the live snapshot last. When the body fits, its record
             * can stay at the far end of the disposable arena, disjoint from
             * every inactive record even if the slots are out of order. */
            active_pos = pos;
            active_len = n;
            if (len - body <= w->bank.capacity) {
                active_data = w->arena + (len - body - n);
                if (read(ctx, pos, active_data, n))
                    return FM1_PROJECT_INVALID;
            }
        } else {
            int rc = stage_record(w, read, ctx, pos, n, slot, temp);
            if (rc == FM1_PROJECT_INVALID)
                return rc;
            if (rc == FM1_PROJECT_FULL) {
                full = 1;
                break;
            }
        }
        pos += n;
    }
    if (!full && seen != used)
        return FM1_PROJECT_INVALID;
    if (active_len && !stream_pattern(w, read, ctx, active_pos, active_len, active_data))
        return FM1_PROJECT_INVALID;
    if (full || w->bank.size > capacity)
        return FM1_PROJECT_FULL;
    if (compact && (!active_len || !compact_tail(w->pattern, w->session, NULL) ||
                    !valid(w->session, FM1_PROJECT_SESSION, vctx)))
        return FM1_PROJECT_INVALID;
    if (session != w->session)
        memcpy(session, w->session, FM1_PROJECT_SESSION);
    if (arena != w->arena)
        memcpy(arena, w->arena, w->bank.size);
    *bank = w->bank;
    bank->arena = arena;
    bank->capacity = capacity;
    *live = *w->pattern;
    *song = w->song;
    w->decoded_version = head[4];
    return FM1_PROJECT_OK;
}
