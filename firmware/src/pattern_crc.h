/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FM1_PATTERN_CRC_H
#define FM1_PATTERN_CRC_H
#include <stdint.h>
#include <stddef.h>
/* Reflected CRC-32, polynomial 0xedb88320. Four steps per entry.
 * One table in the image. Host tests can link each reader independently. */
#if defined(FM1_DEVICE) && defined(FM1_PATTERN_DEVICE) && FM1_PATTERN_DEVICE
extern const uint32_t fm1_crc_steps[16];
#else
#define FM1_PATTERN_CRC_LOCAL 1
#endif
#if defined(FM1_PATTERN_CRC_LOCAL) || defined(FM1_PATTERN_CRC_DEFINE)
#ifdef FM1_PATTERN_CRC_LOCAL
static
#endif
const uint32_t fm1_crc_steps[16] = {
    0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
    0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
    0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
    0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
};
#endif
static inline uint32_t fm1_crc_byte(uint32_t c, uint8_t b) {
    c ^= b;
    c = (c >> 4) ^ fm1_crc_steps[c & 15u];
    return (c >> 4) ^ fm1_crc_steps[c & 15u];
}
static inline uint32_t fm1_crc_extend(uint32_t c, const uint8_t *p, size_t n) {
    while (n--)
        c = fm1_crc_byte(c, *p++);
    return c;
}
#endif
