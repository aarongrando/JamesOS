/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FM1_PROJECT_RESTORE_INFO_H
#define FM1_PROJECT_RESTORE_INFO_H
#include "instrument_session_v17.h"
#include "pattern_project.h"

/* 0xDB still returns PEX 1 for the existing empty request. An explicit
 * request for PEX 2 also gets the highest restorable envelope and session
 * and two independent features of the slot loader and working-copy writer.
 * Reading an existing v8 slot does not authorize restoring v8 over USB. */
enum { FM1_RESTORE_SHARED_PATTERNS = 1, FM1_RESTORE_RETRY_COMPRESSION = 2 };
static inline int fm1_project_restore_info(const uint8_t *body, uint32_t n,
                                            uint8_t *reply, uint32_t *length)
{
    if (n && (n != 1u || !body || body[0] != 2u)) return 0;
    reply[0] = 'P'; reply[1] = 'E'; reply[2] = 'X';
    reply[3] = n ? 2u : 1u;
    if (n) {
        reply[4] = FM1_PROJECT_ENVELOPE_VERSION;
        reply[5] = BR_V17_VERSION;
        reply[6] = FM1_RESTORE_SHARED_PATTERNS | FM1_RESTORE_RETRY_COMPRESSION;
    }
    *length = n ? 7u : 4u;
    return 1;
}
#endif
