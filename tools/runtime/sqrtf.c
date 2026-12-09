/* SPDX-License-Identifier: MIT-0
 * sqrtf for the pi32v2-llvm build of JamesOS: replaces newlib's libm.a members wf_sqrt.o/ef_sqrt.o
 * (sqrtf -> __ieee754_sqrtf), the only code the vendor link takes from the toolchain's libraries.
 * IEEE-754 binary32 square root, correctly rounded to nearest-even, integers only (the AC79 FPU has
 * no square-root instruction). Correct rounding makes the result unique, so it equals newlib's for
 * every input except the payload of a NaN returned for a NaN input. Checked on the host against the
 * host's sqrtf for all 2^32 bit patterns (runtime/test_sqrtf.c). */
#include <stdint.h>

static inline uint32_t bits_of(float x) { union { float f; uint32_t u; } v; v.f = x; return v.u; }
static inline float float_of(uint32_t u) { union { float f; uint32_t u; } v; v.u = u; return v.f; }

float sqrtf(float x)
{
    uint32_t ix = bits_of(x);
    if ((ix & 0x7fffffffu) == 0) return x;                   /* +-0 */
    if (ix >= 0x7f800000u) {                                  /* negative, NaN or +inf */
        if (ix == 0x7f800000u) return x;                      /* +inf */
        if ((ix & 0x7fffffffu) > 0x7f800000u) return x + x;   /* NaN: quiet it */
        return float_of(0x7fc00000u);                         /* negative: NaN */
    }
    int32_t e = (int32_t)(ix >> 23);
    uint32_t m = ix & 0x007fffffu;
    if (e == 0) {                                             /* subnormal: normalise */
        while (!(m & 0x00800000u)) { m <<= 1; --e; }
        ++e;
    }
    m |= 0x00800000u;                                         /* 1.f, 24 bits */
    e -= 127;
    if (e & 1) m <<= 1;                                       /* make the exponent even */
    e >>= 1;                                                  /* floor(e/2) */
    /* m holds the significand scaled by 2^23 (or 2^24 after the shift above). Compute
     * q = floor(sqrt(m * 2^25)), 25 bits, by restoring bit-by-bit square root. */
    uint32_t q = 0, s = 0, r = 0x01000000u;                   /* r: current result bit */
    m <<= 1;
    while (r) {
        uint32_t t = s + r;
        if (t <= m) { s = t + r; m -= t; q += r; }
        m <<= 1;
        r >>= 1;
    }
    /* q has 25 bits (24 + one rounding bit); m != 0 means inexact (sticky). */
    /* Round to nearest: add the rounding bit. An exact tie (rounding bit set, m == 0) cannot occur
     * for a square root; the second line keeps ties-to-even regardless. */
    if (m) q += q & 1u;
    else q += q & 1u & (q >> 1);
    q >>= 1;
    uint32_t out = (q - 0x00800000u) + ((uint32_t)(e + 126) << 23) + 0x00800000u;
    return float_of(out);
}
