/* SPDX-License-Identifier: GPL-3.0-only */
/* FM-1 startup, before any RAM code may run. See tools/ram_code.py.
 * The instruction stream and distances are in 16-bit units. The first
 * two little-endian words hold the bit count and CRC32 of the result. */
#pragma once
#include <stdint.h>

typedef struct {
    const uint16_t *data;
    uint32_t at, bits;
} fm1_ram_bits;

static int fm1_ram_take(fm1_ram_bits *s, uint32_t n)
{
    uint32_t at = s->at, shift = at & 15u;
    if (!n) return 0;
    if (n > s->bits - at) return -1;
    s->at += n;
    uint32_t v = (uint32_t)s->data[at >> 4] << 16;
    if (shift + n > 16u) v |= s->data[(at >> 4) + 1u];
    return (int)((v << shift) >> (32u - n));
}

/* Read a positive count. The leading zeros extend the suffix by one
 * bit each. No count can reach 32768 in the RAM code reservation. */
static uint32_t fm1_ram_count(fm1_ram_bits *s, uint32_t base)
{
    for (uint32_t width = base; width < 15u; ++width) {
        int bit = fm1_ram_take(s, 1u);
        if (bit < 0) return 0;
        if (bit) {
            int tail = fm1_ram_take(s, width);
            if (tail < 0) return 0;
            return (1u << width) + (uint32_t)tail - (1u << base) + 1u;
        }
    }
    return 0;
}

static __attribute__((noinline)) int fm1_unpack_ram_code(const uint16_t *src, uint32_t available,
                                                        volatile uint16_t *dst, uint32_t count)
{
    if (available < 8u || !count || count > 16384u) return 0;
    uint32_t bits = src[0] | ((uint32_t)src[1] << 16);
    uint32_t expected = src[2] | ((uint32_t)src[3] << 16);
    if (bits > 17u * count || ((bits + 15u) / 16u) * 2u > available - 8u) return 0;
    fm1_ram_bits stream = {src + 4, 0, bits};
    uint32_t at = 0;
    while (at < count) {
        int tag = fm1_ram_take(&stream, 1u);
        if (tag < 0) return 0;
        if (!tag) {
            int v = fm1_ram_take(&stream, 16u);
            if (v < 0) return 0;
            dst[at++] = (uint16_t)v;
        } else {
            uint32_t back = fm1_ram_count(&stream, 5u);
            uint32_t n = fm1_ram_count(&stream, 0u);
            if (!back || back > at || !n || n > count - at) return 0;
            for (; n; --n, ++at) dst[at] = dst[at - back];
        }
    }
    if (stream.at != bits) return 0;
    /* Verify readback from SRAM. The normal crc32 routine is itself
     * part of the image we are checking, so run this loop from flash. */
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < count; ++i) {
        crc ^= dst[i];
        for (uint32_t k = 0; k < 16u; ++k)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc == expected;
}
