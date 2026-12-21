/* SPDX-License-Identifier: GPL-3.0-only */
/* Host reference only. The byte addresses below are partition relative.
 * No chip register mappings or hardware qualifications are supplied. */
#ifndef FM1_FIXTURE_SAVE_SLICES_H
#define FM1_FIXTURE_SAVE_SLICES_H
#if defined(FM1_DEVICE) || defined(FM1_PATTERN_DEVICE) || defined(__pi32v2__) || defined(__PI32V2__) || \
    !defined(FM1_SAVE_SLICES_FIXTURE) || !FM1_SAVE_SLICES_FIXTURE
#error "save slices require an isolated host fixture"
#endif
#include "pattern_pair_stream.h"
#include "pattern_save_window.h"

/* Reference and compact layouts must use the same definition in both
 * translation units. The compact writer plans one pair per SL_PLAN. */
#ifndef FM1_SLICES_COMPACT
#define FM1_SLICES_COMPACT 0
#endif
enum sl_result { SL_NEW, SL_PENDING, SL_PLAN, SL_CANCELLED, SL_DENIED, SL_FAILED, SL_HELD, SL_SAVED };
enum sl_proof {
    SL_PART = 1, SL_SUSPEND = 2, SL_READ_MODE = 4, SL_WORKER = 8, SL_IRQ = 16,
    SL_RESET = 32, SL_CLOCK = 64, SL_TRANSFER = 128, SL_PROOFS = 255
};
/* All callbacks are serialized, synchronous and bounded. Return exactly 1
 * on success except STATUS, which returns a qualified logical observation
 * or an error. A transport error must never be synthesized as IDLE.
 * CLAIM may return 0 only for a clean refusal with no lease acquired.
 * PROBE independently verifies the restore condition (including a known
 * readable nonconstant sentinel outside the affected region). Failed or
 * stale all-zero status samples cannot authorize XIP on their own.
 * CLAIM excludes other storage users across grants. CHECK confirms the same
 * transaction and all qualification proofs. PARK drains and fences CPU1.
 * AUTHORIZE independently pins a particular target under that transaction.
 * The bus stays inaccessible to other users until RESTORE, including faults. */
enum sl_action {
    SL_CLAIM, SL_CHECK, SL_RELEASE, SL_PARK, SL_ENTER, SL_PROBE, SL_RESTORE, SL_UNPARK,
    SL_AUTHORIZE, SL_STATUS, SL_READ, SL_WREN, SL_ERASE, SL_PROGRAM, SL_RESUME,
    SL_ADVANCE, SL_PAUSE
};
enum sl_observation { SL_IDLE = 10, SL_ENABLED, SL_BUSY, SL_ERASE_PAUSED, SL_PROGRAM_PAUSED };
typedef struct {
    void *ctx;
    int (*op)(void *, enum sl_action, uint32_t token, uint32_t arg, uint8_t *page);
    uint32_t (*now)(void *);
    pps_validate validate;
    void *validator;
    uint8_t role[16];
    unsigned require_named; /* QuickSave needs the same existing named destination. */
    /* Optional host port with microsecond bounds and an independent 24 MHz
     * timing sample. Once selected the legacy window API is unavailable. */
    int (*observe)(void *, fm1_save_sample *);
} sl_port;
/* Ticks on a common wrapping clock. overhead includes both worker transitions,
 * all status transfers, suspend latency, controller transitions and cache work.
 * transfer bounds each full page including command framing. */
typedef struct {
    uint32_t proofs, period, max_scan_gap, irq_cap, guard;
    uint32_t overhead, transfer, erase_quantum, program_quantum, max_slices;
} sl_bounds;
typedef struct {
    uint32_t sequence, edge, next_scan, missed;
} sl_window;
typedef struct {
    sl_port port;
    sl_bounds bounds;
    enum sl_result result;
    uint32_t token, slot, length, edge_sequence, last_edge, slices;
    unsigned phase, pair, index, have_edge, claimed, started, paused, verified, running;
    uint32_t target[2];
    fm1_save_window gate;
    char name[PS_NAME_BYTES];
#if !FM1_SLICES_COMPACT
    uint8_t payload[PPS_MAX_PAYLOAD];
#endif
    uint8_t image[2][2 * PS_SECTOR], page[256];
} sl_writer;

/* Single caller, zero-initialized writer. Inputs are disjoint from it.
 * The caller supplies a coherent frozen payload and unique transaction token.
 * This host state is deliberately too large for the target. */
enum sl_result sl_begin(sl_writer *, const sl_port *, const sl_bounds *, uint32_t token,
                        unsigned slot, const char *name, const uint8_t *payload, uint32_t length);
enum sl_result sl_step(sl_writer *, sl_window);
enum sl_result sl_poll(sl_writer *);
/* CPU-only planning runs separately from the bounded bus steps. */
enum sl_result sl_plan(sl_writer *);
int sl_cancel(sl_writer *);
int sl_restart_allowed(const sl_writer *);
#endif
