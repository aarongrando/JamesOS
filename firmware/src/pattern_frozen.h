/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FM1_PATTERN_FROZEN_H
#define FM1_PATTERN_FROZEN_H
#include "pattern_project_adapter.h"
#include "pattern_owner.h"
#include <string.h>

static uint8_t *br_v17_pattern_block_fix(uint8_t *, unsigned);

/* A foreground-only loan while waiting for STOP. Keep the session in the
 * load buffer (only its first 576 bytes), the live pattern in the pending buffer plus this tail and
 * the inactive records in the load arena. Do not retain engine pointers. */
typedef struct {
    uint8_t tail[sizeof(br_pattern_snapshot) - FM1_PROJECT_SESSION];
    uint8_t slot_plus_one, committing, prepared;
} br_frozen_save;

/* The caller holds the pattern publication claim. The audio IRQ can still
 * run: discard both snapshots if even one block ran across the reads. The
 * foreground owns the inactive bank, so the copy after this check is stable. */
static int br_frozen_capture(br_frozen_save *f, unsigned slot, fm1_project_adapter *a,
        uint8_t *arena, size_t capacity, br_pattern_snapshot *temp,
        uint8_t *session, uint8_t *pending, const volatile uint32_t *blocks,
        int (*capture)(uint8_t *, size_t)) {
    if (f->slot_plus_one || slot >= FM1_PROJECT_WORKING_ID) return FM1_PROJECT_BUSY;
    for (unsigned attempt = 0; attempt < 2; ++attempt) {
        uint32_t epoch = *blocks;
        __asm__ volatile("" ::: "memory");
        if (!capture(session, FM1_PROJECT_SESSION) || br_pattern_snapshot_capture(temp))
            return FM1_PROJECT_BUSY;
        __asm__ volatile("" ::: "memory");
        if (*blocks != epoch) continue;
        int rc = br_ps_freeze_bank(&a->bank, &a->song, arena, capacity);
        if (rc != BR_BANK_OK) return rc == BR_BANK_FULL ? PFS_FULL : FM1_PROJECT_BUSY;
        memcpy(pending, temp, FM1_PROJECT_SESSION);
        memcpy(f->tail, (uint8_t *)temp + FM1_PROJECT_SESSION, sizeof f->tail);
        f->prepared = 0;
        f->slot_plus_one = (uint8_t)(slot + 1u);
        return PFS_OK;
    }
    return FM1_PROJECT_BUSY;
}

static int br_frozen_block(const br_frozen_save *f, unsigned index,
                           uint8_t *session, const uint8_t *pending) {
    uint8_t *out = fm1_project_pattern_block(pending, f->tail, index, session);
    if (!out) return 0;
    br_v17_pattern_block_fix(out, index);
    return 1;
}

/* One foreground slice after the transport and input tick. The snapshot
 * loans remain immutable through later edits, switches and audio IRQs.
 * A slice emits at most 512 bytes and fixes at most 256 values. */
static int br_frozen_prepare(br_frozen_save *f, uint8_t *session, const uint8_t *pending) {
    if (!f->slot_plus_one || f->committing || f->prepared >= FM1_PROJECT_PATTERN_BLOCKS ||
        !br_frozen_block(f, f->prepared, session, pending)) return 0;
    ++f->prepared;
    return 1;
}

/* Only while the worker is parked and all four loans have transferred
 * to the synchronous writer. Move the frozen bank out of the load arena
 * before the first slot validation. Preserve the newer live edit buffer. */
static int br_frozen_stage(const br_frozen_save *f, fm1_project_adapter *a,
                           uint8_t *spare, size_t capacity) {
    if (!f->slot_plus_one || !f->committing || !spare ||
        a->bank.arena != a->arena || a->bank.size > capacity ||
        a->bank.size > a->arena_capacity || a->live == a->work->pattern) return 0;
    memcpy(spare, a->arena, a->bank.size);
    a->bank.arena = spare;
    a->bank.capacity = capacity;
    memcpy(a->live, a->previous, FM1_PROJECT_SESSION);
    memcpy((uint8_t *)a->live + FM1_PROJECT_SESSION, f->tail, sizeof f->tail);
    /* A short wait or skipped ticks must still yield a complete session. */
    for (unsigned b = f->prepared; b < FM1_PROJECT_PATTERN_BLOCKS; ++b)
        if (!br_frozen_block(f, b, a->session, a->previous)) return 0;
    return 1;
}
#endif
