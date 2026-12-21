/* rv2 per-sample loop. SPDX-License-Identifier: GPL-3.0-only
 * Include once, from the file that drives it (rv2_ctl.c). rv2_core_run() is a
 * single static function with no calls out; every helper below is a macro:
 *   RV2_TZ15      Q15 product rounded toward zero (allpasses, end mode)
 *   RV2_SAT16     clamp to +-32767
 *   RV2_LN        per-line field access (SoA or struct-of-lines, rv2.h)
 * Tables it reads: rv2_off[], rv2_blen[] (SoA layout only), rv2_ap_off/len[].
 * Integer only. Products are 32x32->32 and bounded as commented. */
#ifndef RV2_CORE_H
#define RV2_CORE_H
#include "instrument_reverb2.h"

#define RV2_TZ15(p) ((p) / 32768)
#define RV2_SAT16(x) ((x) > 32767 ? 32767 : (x) < -32767 ? -32767 : (x))
#define RV2_KNEE 24575
#define RV2_OUT_MAX 65535

/* 8-bit logarithmic storage for the long pre-delay. Compact input keeps the
 * whole 1/8 note at 60 BPM in RAM; the short path remains 16-bit full-rate. */
static inline __attribute__((always_inline)) uint8_t rv2_sync_encode(int32_t x)
{
    uint32_t neg = x < 0, mag = (uint32_t)(x < 0 ? -x : x);
    uint32_t exponent, mantissa;
    mag += 132u; if (mag > 32767u) mag = 32767u;
    exponent = 31u - (uint32_t)__builtin_clz(mag | 255u) - 7u;
    mantissa = (mag >> (exponent + 3u)) & 15u;
    return (uint8_t)((neg << 7) | (exponent << 4) | mantissa);
}
static inline __attribute__((always_inline)) int32_t rv2_sync_decode(uint8_t v)
{
    int32_t mag = (int32_t)((((uint32_t)(v & 15u) << 3) + 132u) << ((v >> 4) & 7u)) - 132;
    return (v & 128u) ? -mag : mag;
}

#define RV2_O0 0
#define RV2_O1 (RV2_O0 + RV2_L0 + RV2_LINE_PAD)
#define RV2_O2 (RV2_O1 + RV2_L1 + RV2_LINE_PAD)
#define RV2_O3 (RV2_O2 + RV2_L2 + RV2_LINE_PAD)
#define RV2_O4 (RV2_O3 + RV2_L3 + RV2_LINE_PAD)
#define RV2_O5 (RV2_O4 + RV2_L4 + RV2_LINE_PAD)
#define RV2_O6 (RV2_O5 + RV2_L5 + RV2_LINE_PAD)
#define RV2_O7 (RV2_O6 + RV2_L6 + RV2_LINE_PAD)
#define RV2_OPRE (RV2_O7 + RV2_L7 + RV2_LINE_PAD)
#define RV2_OSW0 (RV2_OPRE + RV2_PRE_LEN)
#define RV2_OSW1 (RV2_OSW0 + RV2_SW0_LEN)
static const uint16_t rv2_off[RV2_LINES] RV2_TABLE(rv2_off) = {RV2_O0, RV2_O1, RV2_O2, RV2_O3, RV2_O4, RV2_O5, RV2_O6, RV2_O7};
static const uint16_t rv2_blen[RV2_LINES] RV2_TABLE(rv2_blen) = {
    RV2_L0 + RV2_LINE_PAD, RV2_L1 + RV2_LINE_PAD, RV2_L2 + RV2_LINE_PAD, RV2_L3 + RV2_LINE_PAD,
    RV2_L4 + RV2_LINE_PAD, RV2_L5 + RV2_LINE_PAD, RV2_L6 + RV2_LINE_PAD, RV2_L7 + RV2_LINE_PAD};
static const uint16_t rv2_ap_len[4] RV2_TABLE(rv2_ap_len) = {RV2_AP0_LEN, RV2_AP1_LEN, RV2_AP2_LEN, RV2_AP3_LEN};
static const uint16_t rv2_ap_off[4] RV2_TABLE(rv2_ap_off) = {0, RV2_AP0_LEN, RV2_AP0_LEN + RV2_AP1_LEN, RV2_AP0_LEN + RV2_AP1_LEN + RV2_AP2_LEN};
#if RV2_LINE_STRUCT && RV2_LINE_PTR
#define RV2_BUF(st, mem, i) ((st)->ln[i].buf)
#define RV2_PUT(st, mem, i, p, w) ((st)->ln[i].buf[p] = (w))
#define RV2_BLEN(st, i) ((st)->ln[i].blen)
#else
#if RV2_LINE_STRUCT
#define RV2_OFF(st, i) ((st)->ln[i].off)
#define RV2_BLEN(st, i) ((st)->ln[i].blen)
#else
#define RV2_OFF(st, i) (rv2_off[i])
#define RV2_BLEN(st, i) (rv2_blen[i])
#endif
#define RV2_BUF(st, mem, i) ((mem) + RV2_OFF(st, i))
#define RV2_PUT(st, mem, i, p, w) ((mem)[RV2_OFF(st, i) + (p)] = (w))
#endif

/* The fused loop shelf takes r[i] to o[i]. Keeping its error biased by half
 * a quantum makes the new biased error just the low bits of the sum:
 * (acc + 8192) - (((acc + 8192) >> 14) << 14). Restore the signed error
 * once per line. The truncating tail still clears the error. */
#define RV2_SHELF(i, error, shelf) \
    if (!end) { \
        int32_t acc = ((RV2_LN(s, i, b) * r[i]) >> 1) - ((RV2_LN(s, i, a) * shelf) >> 1) + error; \
        int32_t q = acc >> 14; \
        error = acc & 16383; \
        shelf += q; \
        o[i] = shelf + ((RV2_LN(s, i, dd) * r[i] + 16384) >> 15); \
    } else { \
        int32_t t = (int32_t)((uint32_t)shelf << 14) + ((RV2_LN(s, i, b) * r[i]) >> 1) - ((RV2_LN(s, i, a) * shelf) >> 1); \
        shelf = (t + ((t >> 31) & 16383)) >> 14; \
        RV2_LN(s, i, e) = 0; \
        o[i] = shelf + RV2_TZ15(RV2_LN(s, i, dd) * r[i]); \
    }

/* Run `frames` input frames (even, <= 2*RV2_SUB) at 44.1 kHz. Sets s->loud
 * bit 0 when any line write exceeds 1 LSB, bit 1 when the network had input. */
static RV2_RAM void rv2_core_run(rv2_state_t *s, const int32_t *in, int32_t *out_l,
                                 int32_t *out_r, unsigned frames)
{
    int16_t *const mem = s->p16;
    /* The fading tail never switches to the truncating quantizers. */
    const uint32_t end = RV2_TAIL_FADE ? 0u : s->end;
    uint32_t loud = s->loud;
    const int32_t gain = s->gout_q10;
    int32_t hp_error = s->hp_e + 16384;   /* carry the rounding bias in the Q15 residue */
#if RV2_LOUD_MAX
    uint32_t lmax = 0u;   /* values above 2 mark a write beyond 1 LSB (loud bit 0) */
#endif
    /* The two 2:1 filters have short histories. Keep each in registers
     * across the whole plan. Even left slots first hold decimated input.
     * The network consumes each before reusing both channels' even slots
     * for the wet signal. No extra block buffer or delay is needed. */
    {
        int32_t h[11];
        for (unsigned k = 0; k < 11; ++k) h[k] = s->dec_h[k];
        int32_t *dec = out_l;
        for (unsigned remaining = frames / 2u; remaining; --remaining, in += 2, dec += 2) {
            int32_t x0 = in[0], x1 = in[1];
            x0 = x0 > 250000 ? 250000 : x0 < -250000 ? -250000 : x0;
            x1 = x1 > 250000 ? 250000 : x1 < -250000 ? -250000 : x1;
            for (int i = 10; i >= 2; --i) h[i] = h[i - 2];
            h[1] = x0; h[0] = x1;
            /* 11-tap half-band. |h| <= 250,000 keeps the sum below 2^28. */
            dec[0] = (256 * h[5] + 150 * (h[4] + h[6]) - 25 * (h[2] + h[8]) +
                      3 * (h[0] + h[10]) + 256) >> 9;
        }
        for (unsigned k = 0; k < 11; ++k) s->dec_h[k] = h[k];
    }
    /* Read up to sixteen samples of one line at a time so the fractional delay and
     * shelf state can stay in registers. Each tap predates the first write:
     * rv2_design starts at >= 40 samples, modulation takes at most 20 and
     * rv2_plan rounds its 32 increments down by less than 32 Q16 units in
     * total. Even the nearer allpass tap is at least 19 samples back.
     * Thus w can advance without wrapping during reads (w - N < blen).
     * Only the writes advance wpos. Each recurrence keeps its sample order. */
#if defined(BR_PRODUCT) && defined(BR_PRODUCT_ID_SMK37) && BR_PRODUCT == BR_PRODUCT_ID_SMK37
    /* The keyboard has a smaller remaining RAM code budget. */
    enum { RV2_TILE = 8 };
#else
    enum { RV2_TILE = 16 };
#endif
    struct { int32_t r[8], o[8]; } tile[RV2_TILE];

    for (unsigned base = 0; base < frames / 2u; base += RV2_TILE) {
        unsigned count = frames / 2u - base;
        if (count > RV2_TILE) count = RV2_TILE;
        int i;
        /* ---- line reads, Q2. First-order allpass fractional delay:
         * D = N + 0.5 + frac, eta = (0.5 - frac)/2 (Q15, |eta| <= 1/4),
         * y = eta (x[n-N] - y[-1]) + x[n-N-1]; unit magnitude at all eta. */
        for (i = 0; i < 8; ++i) {
            /* Only this line consumes its allpass and shelf history during
             * the tile. Carry both locally across samples, including wraps,
             * and commit the final values before the next tile. */
            const int16_t *buf = RV2_BUF(s, mem, i);
            int32_t blen = RV2_BLEN(s, i), w = RV2_LN(s, i, wpos), dq = RV2_LN(s, i, d);
#if RV2_FUSE_SHELF
            int32_t error = RV2_LN(s, i, e) + 8192, shelf = RV2_LN(s, i, s);
#endif
            int32_t yap = RV2_LN(s, i, yap);
            int32_t inc = RV2_LN(s, i, inc);
            int32_t phase = dq - 32768;
#if !RV2_INT_READS
            /* The delay ramp is linear. If the integer tap stays put through
             * the next tile and neither tap wraps, the older sample is
             * the newer sample from the previous iteration. The full tile
             * check is conservative for a partial group. */
            int32_t whole = phase >> 16;
            int32_t start = w - whole;
            if (start < 0) start += blen;
            int32_t last = phase + RV2_TILE * inc;
            if (__builtin_expect((last >> 16) == whole &&
                                 (uint32_t)(start - 1) < (uint32_t)blen - RV2_TILE, 1)) {
                int32_t fraction = 32768 - (phase & 65535);
                int32_t old = 4 * buf[start - 1];
                for (unsigned t = 0; t < count; ++t) {
                    int32_t *r = tile[t].r;
#if RV2_FUSE_SHELF
                    int32_t *o = tile[t].o;
#endif
                    int32_t next = 4 * buf[start + t];
                    int32_t eta = fraction >> 2;
                    int32_t y = ((eta * (next - yap) + 16384) >> 15) + old;
                    yap = r[i] = y;
                    old = next;
                    fraction -= inc;
#if RV2_FUSE_SHELF
                    RV2_SHELF(i, error, shelf)
#endif
                }
                dq += inc * (int32_t)count;
            } else
#endif
            {
                for (unsigned t = 0; t < count; ++t, ++w) {
                    int32_t *r = tile[t].r;
#if RV2_FUSE_SHELF
                    int32_t *o = tile[t].o;
#endif
#if RV2_INT_READS
                    if (i & 1) {
                        int32_t i0 = w - (phase >> 16) - 1;
                        if (i0 < 0) i0 += blen;
                        r[i] = 4 * buf[i0];
                    } else
#endif
                    {
                        int32_t eta = (32768 - (phase & 65535)) >> 2;
                        int32_t i0 = w - (phase >> 16), i1, y;
                        if (i0 < 0) i0 += blen;
                        i1 = i0 - 1; if (i1 < 0) i1 += blen;
                        /* eta < 2^13, (4 buf - y) < 2^18 */
                        y = ((eta * (4 * buf[i0] - yap) + 16384) >> 15) + 4 * buf[i1];
                        yap = y;
                        r[i] = y;
                    }
                    phase += inc;
#if RV2_FUSE_SHELF
                    RV2_SHELF(i, error, shelf)
#endif
                }
                dq = phase + 32768;
            }
#if RV2_FUSE_SHELF
            RV2_LN(s, i, s) = shelf;
            if (!end) RV2_LN(s, i, e) = error - 8192;
#endif
            RV2_LN(s, i, yap) = yap;
            RV2_LN(s, i, d) = dq;
        }
        for (unsigned j = 0; j < count; ++j) {
            unsigned f = 2u * (base + j);
            /* All eight shelf outputs are consumed before the transform
             * writes its first result, so feedback can reuse that row. */
            int32_t *r = tile[j].r, *o = tile[j].o, *v = o;
            int32_t x, ol, orr;
            x = out_l[f];
            /* ---- send -> line domain (|x| < 2^18, gin_q12 < 2^12) */
            x = (x * s->gin_q12 + 2048) >> 12;
            x = RV2_SAT16(x);
            /* ---- short input diffusers, int32 pool, products toward zero */
            int32_t g0 = s->ap_g[0], g1 = s->ap_g[1];
            for (i = 0; i < 4; ++i) {
                int32_t *ab = s->p32 + rv2_ap_off[i];
                int32_t p = s->ap_pos[i], d = ab[p], g = i < 2 ? g0 : g1;
                int32_t vv = x - RV2_TZ15(d * g);
                ab[p] = vv;
                x = d + RV2_TZ15(vv * g);
                if (__builtin_expect(++p == rv2_ap_len[i], 0)) p = 0;
                s->ap_pos[i] = (uint16_t)p;
            }
            x = RV2_SAT16(x);
            /* The extra delay precedes the normal pre-delay and early reflections.
             * A zero extension is transparent, but the ring stays current so enabling
             * sync does not replay stale audio. */
            if (s->sync_pre) {
                uint32_t w = s->sync_pos, d = s->sync_d;
                if (!s->sync_mode) {
                    int32_t delayed = x;
                    if (d) delayed = s->sync_pre[w >= d ? w - d : w + RV2_SYNC_PRE_LEN - d];
                    s->sync_pre[w] = (int16_t)x;
                    if (__builtin_expect(++w == RV2_SYNC_PRE_LEN, 0)) w = 0u;
                    s->sync_pos = (uint16_t)w;
                    x = delayed;
                } else {
                    /* 3:1, triangular anti-alias filter and linear reconstruction.
                     * The five input taps sum to nine; all arithmetic is bounded. */
                    uint8_t *buf = (uint8_t *)s->sync_pre;
                    int32_t h0 = s->sync_hist[0], h1 = s->sync_hist[1];
                    int32_t h2 = s->sync_hist[2], h3 = s->sync_hist[3];
                    uint32_t phase = s->sync_phase, age, q, rem, a, b;
                    /* Do not let the tail manager clear audio still in this long
                     * delay while the network is waiting for it to arrive. */
                    if (x) s->sync_pending = (uint16_t)(d + 1u);
                    else if (s->sync_pending) --s->sync_pending;
                    if (s->sync_pending) loud |= 3u;
                    if (!phase) {
                        int32_t filtered = (x + 2*h0 + 3*h1 + 2*h2 + h3) / 9;
                        buf[w] = rv2_sync_encode(filtered);
                        if (++w == RV2_SYNC_PRE_COMP_LEN) w = 0u;
                        s->sync_pos = (uint16_t)w;
                    }
                    s->sync_hist[3] = (int16_t)h2; s->sync_hist[2] = (int16_t)h1;
                    s->sync_hist[1] = (int16_t)h0; s->sync_hist[0] = (int16_t)x;
                    s->sync_phase = (uint8_t)(phase == 2u ? 0u : phase + 1u);
                    /* The filter itself contributes two core samples of delay. */
                    age = d > phase + 2u ? d - phase - 2u : 0u;
                    q = age / 3u; rem = age - q * 3u;
                    a = w > q ? w - 1u - q : w + RV2_SYNC_PRE_COMP_LEN - 1u - q;
                    b = a ? a - 1u : RV2_SYNC_PRE_COMP_LEN - 1u;
                    x = (rv2_sync_decode(buf[a]) * (int32_t)(3u - rem) + rv2_sync_decode(buf[b]) * (int32_t)rem) / 3;
                }
            }
            /* ---- pre-delay (holds the diffused input) + early-reflection taps */
            {
                const int16_t *pb = mem + RV2_OPRE;
                int32_t w = s->pre_pos, ri = w - s->pre_d;
                if (ri < 0) ri += RV2_PRE_LEN;
                mem[RV2_OPRE + w] = (int16_t)x;
                x = pb[ri];
                if (s->er_g) {
                    int32_t t0, t1, t2, t3, j;
                    j = w - s->er_d[0]; if (j < 0) j += RV2_PRE_LEN; t0 = pb[j];
                    j = w - s->er_d[1]; if (j < 0) j += RV2_PRE_LEN; t1 = pb[j];
                    j = w - s->er_d[2]; if (j < 0) j += RV2_PRE_LEN; t2 = pb[j];
                    j = w - s->er_d[3]; if (j < 0) j += RV2_PRE_LEN; t3 = pb[j];
                    s->er_l = ((t0 + t1 - t2 + t3) * s->er_g) >> 10;   /* Q12 gain -> Q2 */
                    s->er_r = ((t0 - t1 + t2 + t3) * s->er_g) >> 10;
                }
                if (__builtin_expect(++w == RV2_PRE_LEN, 0)) w = 0;
                s->pre_pos = (uint16_t)w;
            }
            /* ---- long swell allpasses, int16 pool (HALL/SPACE) */
            if (s->sw_g) {
                int32_t k;
                for (k = 0; k < 2; ++k) {
                    int16_t *ab = mem + (k ? RV2_OSW1 : RV2_OSW0);
                    int32_t p = s->sw_pos[k], d = ab[p], vv;
                    vv = x - RV2_TZ15(d * s->sw_g);
                    vv = RV2_SAT16(vv);
                    ab[p] = (int16_t)vv;
                    x = d + RV2_TZ15(vv * s->sw_g);
                    if (__builtin_expect(++p == (k ? RV2_SW1_LEN : RV2_SW0_LEN), 0)) p = 0;
                    s->sw_pos[k] = (uint16_t)p;
                }
            }
            if (x) loud |= 3u;
            /* ---- outputs: orthogonal sign sets over all 8 lines; bloom: lines 4..7 */
            if (!s->bloom) {
                int32_t mid = r[0] + r[3] + r[5] - r[7];
                int32_t side = r[1] - r[2] - r[4] + r[6];
                ol  = s->er_l + mid + side;
                orr = s->er_r + mid - side;
            } else {
                int32_t mid = r[4] + r[7], side = r[5] - r[6];
                ol = mid + side;
                orr = mid - side;
            }

            /* ---- loop shelf H = Gh + (Gl-Gh)(1-p)/(1-p z^-1), 1/sqrt8 folded in.
             * State s Q2. |b r|,|a s|,|dd r| < 2^30.5; halved before subtracting.
             * Normal: first-order error feedback. End: truncate new state to zero. */
#if !RV2_FUSE_SHELF
            if (!end) {
                for (i = 0; i < 8; ++i) {
                    int32_t acc = ((RV2_LN(s, i, b) * r[i]) >> 1) - ((RV2_LN(s, i, a) * RV2_LN(s, i, s)) >> 1) + RV2_LN(s, i, e);
                    int32_t q = (acc + 8192) >> 14;
                    RV2_LN(s, i, e) = acc - (q << 14);
                    RV2_LN(s, i, s) += q;
                    o[i] = RV2_LN(s, i, s) + ((RV2_LN(s, i, dd) * r[i] + 16384) >> 15);
                }
            } else {
                for (i = 0; i < 8; ++i) {
                    int32_t t = (RV2_LN(s, i, s) << 14) + ((RV2_LN(s, i, b) * r[i]) >> 1) - ((RV2_LN(s, i, a) * RV2_LN(s, i, s)) >> 1);
                    RV2_LN(s, i, s) = (t + ((t >> 31) & 16383)) >> 14;
                    RV2_LN(s, i, e) = 0;
                    o[i] = RV2_LN(s, i, s) + RV2_TZ15(RV2_LN(s, i, dd) * r[i]);
                }
            }
#endif
            /* Inject directly into the transform outputs. In bloom mode
             * only lines 0..3 receive input. Line 0 takes it after HP. */
            x *= 4;
            int32_t late = s->bloom ? 0 : x;
            /* ---- 8-point fast Walsh-Hadamard transform (unnormalised) */
            {
                int32_t a0 = o[0] + o[1], a1 = o[0] - o[1], a2 = o[2] + o[3], a3 = o[2] - o[3];
                int32_t a4 = o[4] + o[5], a5 = o[4] - o[5], a6 = o[6] + o[7], a7 = o[6] - o[7];
                int32_t b0 = a0 + a2, b2 = a0 - a2, b1 = a1 + a3, b3 = a1 - a3;
                int32_t b4 = a4 + a6, b6 = a4 - a6, b5 = a5 + a7, b7 = a5 - a7;
                v[0] = b0 + b4; v[4] = b0 - b4 - late;
                v[1] = b1 + b5 - x; v[5] = b1 - b5 + late;
                v[2] = b2 + b6 + x; v[6] = b2 - b6 - late;
                v[3] = b3 + b7 + x; v[7] = b3 - b7 - late;
            }
            /* ---- shared high-pass on line 0: y = (1-c/2)(x-lz), lz += c(x-lz).
             * |v0| < 2^19, hp_c < 2^13. Bypassed and cleared in end mode. */
            if (!end) {
                int32_t dlt = v[0] - s->hp_lz, acc = s->hp_c * dlt + hp_error, q = acc >> 15;
                hp_error = acc & 32767;
                s->hp_lz += q;
                v[0] = dlt - (q >> 1);
            } else { s->hp_lz = 0; hp_error = 16384; }
            v[0] += x;
            { int32_t a0 = v[0] < 0 ? -v[0] : v[0]; if (a0 > s->blk_peak) s->blk_peak = a0; s->blk_abs += (uint32_t)a0; }
            /* ---- output gain, then width (|l| < 2^18, gout_q10 < 2^12, |width| <= 2^15) */
            {
#if RV2_LINE_GAIN == 1
                int32_t l = (ol + 2) >> 2, rr = (orr + 2) >> 2, lw, rw;
                l = (l * gain + 512) >> 10;
                rr = (rr * gain + 512) >> 10;
#else
                /* One rounding from the Q2 sum: the same product range as above, since gout_q10 holds gout / RV2_LINE_GAIN. */
                int32_t l = (ol * gain + 2048) >> 12, rr = (orr * gain + 2048) >> 12, lw, rw;
#endif
                lw = l + ((s->width_q15 * (rr >> 5)) >> 10);
                rw = rr + ((s->width_q15 * (l >> 5)) >> 10);
                out_l[f] = lw; out_r[f] = rw;
            }
        }
        /* ---- Q2 -> int16 with error feedback (end: toward zero), soft knee, store */
        for (i = 0; i < 8; ++i) {
            int32_t w, p = RV2_LN(s, i, wpos), length = RV2_BLEN(s, i);
            int32_t error = RV2_LN(s, i, es) + 2;   /* same bias trick, now Q2 */
#if RV2_LOUD_MAX && !defined(RV2_HOST_DIAG)
            /* All reads are complete and this job owns each ring. For a
             * contiguous run, write the linear result and check its peak
             * once, before narrowing can hide an overload. If the knee
             * was crossed, replay from the original residue below. The
             * slow path overwrites the entire run before any tap sees it. */
            if (RV2_TILE == 16 && !end && (uint32_t)p + count < (uint32_t)length) {
                int32_t e = error;
                uint32_t peak = 0;
                int16_t *dst = RV2_BUF(s, mem, i) + p;
                for (unsigned j = 0; j < count; ++j) {
                    int32_t t = tile[j].o[i] + e;
                    e = t & 3;
                    int32_t value = t >> 2;
                    dst[j] = (int16_t)value;
                    uint32_t a = (uint32_t)(value < 0 ? -value : value);
                    peak = peak > a ? peak : a;
                }
                if (__builtin_expect(peak <= RV2_KNEE, 1)) {
                    if (peak > 1) lmax = 3u;
                    RV2_LN(s, i, es) = e - 2;
                    RV2_LN(s, i, wpos) = (uint16_t)(p + count);
                    continue;
                }
            }
#endif
            for (unsigned j = 0; j < count; ++j) {
                const int32_t *v = tile[j].o;
                if (!end) { int32_t t = v[i] + error; w = t >> 2; error = t & 3; }
                else w = (v[i] + ((v[i] >> 31) & 3)) >> 2;
                if (__builtin_expect((uint32_t)(w + RV2_KNEE) > 2u * RV2_KNEE, 0)) {
                    int32_t mag = w < 0 ? -w : w, ex = mag - RV2_KNEE;
                    mag = ex >= 16384 ? 32767 : mag - ((ex * ex) >> 15);
                    w = w < 0 ? -mag : mag;
                }
#if RV2_LOUD_MAX
                { uint32_t uw = (uint32_t)(w + 1); lmax = uw > lmax ? uw : lmax; }
#else
                loud |= (uint32_t)(w + 1) > 2u;
#endif
#ifdef RV2_HOST_DIAG
                { int32_t aw = (v[i] < 0 ? -v[i] : v[i]) >> 2; if (aw > s->peak_line) s->peak_line = aw; }
#endif
                RV2_PUT(s, mem, i, p, (int16_t)w);
                if (__builtin_expect(++p == length, 0)) p = 0;
            }
            if (!end) RV2_LN(s, i, es) = error - 2;
            RV2_LN(s, i, wpos) = (uint16_t)p;
        }
    }
    /* 1:2 interpolation. Read each wet sample before replacing it with
     * the half-sample point and writing the delayed centre beside it. */
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
    for (int ch = 0; ch < 2; ++ch) {
        int32_t *out = ch ? out_r : out_l;
        int32_t *u = ch ? s->up_r : s->up_l;
        int32_t a[6];
        for (int k = 0; k < 6; ++k) a[k] = u[k];
        for (unsigned remaining = frames / 2u; remaining; --remaining, out += 2) {
            int32_t m;
            for (int k = 5; k >= 1; --k) a[k] = a[k - 1];
            a[0] = out[0];
#if RV2_UPSAMPLE_TAPS == 4
            m = (9 * (a[2] + a[3]) - (a[1] + a[4]) + 8) >> 4;
#else
            m = (150 * (a[2] + a[3]) - 25 * (a[1] + a[4]) + 3 * (a[0] + a[5]) + 128) >> 8;
#endif
            out[0] = m > RV2_OUT_MAX ? RV2_OUT_MAX : m < -RV2_OUT_MAX ? -RV2_OUT_MAX : m;
            out[1] = a[2] > RV2_OUT_MAX ? RV2_OUT_MAX : a[2] < -RV2_OUT_MAX ? -RV2_OUT_MAX : a[2];
        }
        for (int k = 0; k < 6; ++k) u[k] = a[k];
    }
#if RV2_LOUD_MAX
    loud |= lmax > 2u;
#endif
    s->hp_e = hp_error - 16384;
    s->loud = loud;
}
#endif
