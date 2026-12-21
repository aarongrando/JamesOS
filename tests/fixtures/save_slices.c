/* SPDX-License-Identifier: GPL-3.0-only */
#include "save_slices.h"
#include <string.h>

enum { CAPTURE, CONFIRM, ERASE, BLANK, PAYLOAD, PRECOMMIT, HEADER, VERIFY, RECHECK };
enum { PAGE = 256, PAGES = PS_SECTOR / PAGE, PAIR = PS_SECTOR * 2 };
#define HALF_RANGE 0x80000000u

static int checkpoint(sl_writer *w, enum fm1_save_event event)
{
    fm1_save_sample s;
    if (w->port.observe(w->port.ctx, &s) != 1) {
        w->gate.stage = SW_FAULT;
        return 0;
    }
    return fm1_save_transition(&w->gate, &s, event);
}

static int call(sl_writer *w, enum sl_action action, uint32_t arg, uint8_t *page)
{
    if (!w->port.observe || w->gate.stage == SW_WAIT || w->gate.stage == SW_DEFER)
        return w->port.op(w->port.ctx, action, w->token, arg, page);
    enum fm1_save_event before = SW_TOUCH, after = SW_TOUCH;
    if (action == SL_PARK) {
        before = SW_REQUEST;
        after = SW_PARKED;
    } else if (action == SL_UNPARK) {
        before = SW_RESUME_BEGIN;
        after = SW_READY;
    } else if (action == SL_CHECK && w->gate.stage == SW_RETIRED) {
        after = SW_FINISH;
    }
    if (after != SW_FINISH && !checkpoint(w, before)) return -1;
    uint32_t reserve = 0;
    switch (action) {
    case SL_READ: reserve = w->bounds.transfer; break;
    case SL_WREN:
    case SL_ERASE:
    case SL_PROGRAM:
        reserve = w->phase == ERASE ? w->bounds.erase_quantum :
                  w->bounds.transfer + w->bounds.program_quantum;
        break;
    case SL_RESUME: reserve = w->phase == ERASE ? w->bounds.erase_quantum : w->bounds.program_quantum; break;
    case SL_ADVANCE: reserve = arg; break;
    default: break;
    }
    if (reserve && !fm1_save_reserve(&w->gate, reserve)) return -1;
    int rc = w->port.op(w->port.ctx, action, w->token, arg, page);
    if (!checkpoint(w, after)) return -1;
    return rc;
}

static int ok(sl_writer *w, enum sl_action action)
{
    return call(w, action, 0, NULL) == 1;
}

static enum sl_result finish(sl_writer *w, enum sl_result result)
{
    if (!ok(w, SL_CHECK) || !ok(w, SL_RELEASE))
        return w->result = SL_HELD;
    w->claimed = 0;
    return w->result = result;
}

int sl_restart_allowed(const sl_writer *w)
{
    return w && !w->running && !w->claimed && !w->paused && w->result != SL_HELD;
}

static uint32_t base(const sl_writer *w, unsigned pair)
{
    return PAIR * (pair ? PS_SLOTS : w->slot);
}

static int blank(const uint8_t *page)
{
    for (unsigned i = 0; i < PAGE; ++i)
        if (page[i] != 0xff)
            return 0;
    return 1;
}

static int qualified(const sl_bounds *b)
{
    if (b->proofs != SL_PROOFS || !b->overhead || !b->transfer || !b->max_slices ||
        !b->erase_quantum || !b->program_quantum || !b->guard ||
        b->period >= HALF_RANGE || b->max_scan_gap >= HALF_RANGE || b->irq_cap >= HALF_RANGE)
        return 0;
    uint64_t pp = (uint64_t)b->transfer + b->program_quantum;
    uint64_t longest = b->overhead + (pp > b->erase_quantum ? pp : b->erase_quantum);
    return longest <= b->irq_cap && longest + b->guard <= b->period &&
           longest + b->guard <= b->max_scan_gap;
}

/* Before the first plan the working image has not been read. It can
 * hold the frozen payload. Once the named plan has validated the exact
 * payload bytes, they remain in its immutable target for the second plan.
 * No digest replaces either full sibling or the post-write byte checks. */
static uint8_t *frozen(sl_writer *w)
{
#if FM1_SLICES_COMPACT
    return w->pair ? w->image[0] + w->target[0] + PAGE : w->image[1];
#else
    return w->payload;
#endif
}

enum sl_result sl_begin(sl_writer *w, const sl_port *port, const sl_bounds *bounds, uint32_t token,
                        unsigned slot, const char *name, const uint8_t *payload, uint32_t length)
{
    if (!w || w->result != SL_NEW || w->running || w->claimed || !token || !port || !port->op ||
        !port->now || !port->validate || !bounds || !qualified(bounds) || slot >= PS_SLOTS ||
        !name || !payload || !length || length > PPS_MAX_PAYLOAD)
        return SL_DENIED;
    unsigned n = 0;
    while (n < PS_NAME_BYTES && name[n] >= 32 && name[n] <= 126)
        ++n;
    if (!n || n == PS_NAME_BYTES || name[n])
        return SL_DENIED;
    w->port = *port;
    w->bounds = *bounds;
    w->slot = slot;
    w->token = token;
    w->length = length;
    memcpy(w->name, name, n + 1);
    memcpy(frozen(w), payload, length);
    w->running = 1;
    int claimed = call(w, SL_CLAIM, 0, NULL);
    w->claimed = claimed != 0;
    w->result = claimed == 1 ? SL_PENDING : claimed == 0 ? SL_DENIED : SL_HELD;
    w->running = 0;
    return w->result;
}

int sl_cancel(sl_writer *w)
{
    if (!w || w->running || w->started || (w->result != SL_PENDING && w->result != SL_PLAN))
        return 0;
    w->running = 1;
    finish(w, SL_CANCELLED);
    w->running = 0;
    return w->result == SL_CANCELLED;
}

/* Prepare both copies with the actual synchronous PPS2 writer over isolated
 * RAM. No flash commands, special recovery paths or unknown-data reclamation. */
static int source(void *ctx, uint32_t offset, void *dst, uint32_t n)
{
    sl_writer *w = ctx;
    if (offset > w->length || n > w->length - offset)
        return -1;
    memcpy(dst, frozen(w) + offset, n);
    return 0;
}

static int read_copy(void *ctx, uint32_t offset, void *dst, uint32_t n)
{
    sl_writer *w = ctx;
    uint32_t off = offset - base(w, w->pair);
    if (off >= PAIR || n > PAIR - off)
        return -1;
    memcpy(dst, w->image[w->pair] + off, n);
    return 0;
}

static int erase_copy(void *ctx, uint32_t offset)
{
    sl_writer *w = ctx;
    uint32_t off = offset - base(w, w->pair);
    if (off != 0 && off != PS_SECTOR)
        return -1;
    w->target[w->pair] = off;
    memset(w->image[w->pair] + off, 255, PS_SECTOR);
    return 0;
}

static int program_copy(void *ctx, uint32_t offset, const void *src, uint32_t n)
{
    sl_writer *w = ctx;
    uint32_t off = offset - base(w, w->pair);
    if (off - w->target[w->pair] >= PS_SECTOR - PAGE || off % PAGE || n != PAGE)
        return -1;
    memcpy(w->image[w->pair] + off, src, PAGE);
    return 0;
}

static int prepare(sl_writer *w)
{
    char work[4] = {'W', (char)('0' + (w->slot + 1) / 10), (char)('0' + (w->slot + 1) % 10), 0};
    pps_store ram = {.ctx = w, .read = read_copy, .program = program_copy, .erase = erase_copy,
                     .validate = w->port.validate, .validate_ctx = w->port.validator};
    memcpy(ram.role, w->port.role, sizeof ram.role);
    unsigned limit = FM1_SLICES_COMPACT ? w->pair + 1 : 2;
    for (; w->pair < limit; ++w->pair) {
        uint32_t slot = w->pair ? PS_SLOTS : w->slot;
        const char *name = w->pair ? work : w->name;
        pps_reader reader;
        int rc = pps_reader_open(&ram, slot, &reader, w->page);
        if (rc != PS_OK && rc != PS_EMPTY)
            return 0;
        if (w->port.require_named && !w->pair) {
            ps_info info;
            if (rc != PS_OK || pps_reader_info(&reader, &info) != PS_OK ||
                memcmp(info.name, w->name, PS_NAME_BYTES))
                return 0;
        }
        unsigned target = rc == PS_EMPTY ? 0 : !reader.copy;
        if (!pps_erase_allowed(&ram, slot, target, w->page) ||
            pps_save(&ram, slot, name, w->length, source, w, w->page, NULL) != PS_OK ||
            w->target[w->pair] != target * PS_SECTOR ||
            memcmp(w->image[w->pair] + target * PS_SECTOR + PAGE, frozen(w), w->length))
            return 0;
    }
    if (w->pair == 1) {
        w->phase = CAPTURE;
        return 1;
    }
    w->pair = w->index = 0;
    w->phase = ERASE;
    return 1;
}

enum sl_result sl_plan(sl_writer *w)
{
    if (!w || w->running || w->result != SL_PLAN)
        return SL_DENIED;
    w->running = 1;
    if (!ok(w, SL_CHECK))
        w->result = SL_HELD;
    else if (!prepare(w))
        finish(w, SL_DENIED);
    else
        w->result = SL_PENDING;
    w->running = 0;
    return w->result;
}

static int sample(sl_writer *w)
{
    int first = call(w, SL_STATUS, 0, NULL);
    return first >= SL_IDLE && first <= SL_PROGRAM_PAUSED &&
           call(w, SL_STATUS, 0, NULL) == first ? first : 0;
}

/* Entered only after a verified park and takeover. A fault leaves the
 * controller in containment. No speculative XIP or worker release. */
static int transfer(sl_writer *w, uint32_t addr, unsigned writing, uint32_t quantum)
{
    int pause = w->phase == ERASE ? SL_ERASE_PAUSED : SL_PROGRAM_PAUSED;
    if (sample(w) != (w->paused ? pause : SL_IDLE))
        return 0;
    if (!writing)
        return call(w, SL_READ, addr, w->page) == 1 && sample(w) == SL_IDLE;
    if (w->paused) {
        if (!ok(w, SL_RESUME))
            return 0;
    } else {
        if (!ok(w, SL_WREN) || sample(w) != SL_ENABLED)
            return 0;
        w->started = 1;
        if (call(w, w->phase == ERASE ? SL_ERASE : SL_PROGRAM, addr,
                 w->phase == ERASE ? NULL : w->page) != 1)
            return 0;
    }
    if (call(w, SL_ADVANCE, quantum, NULL) != 1)
        return 0;
    int status = sample(w);
    if (status == SL_BUSY) {
        if (!ok(w, SL_PAUSE))
            return 0;
        status = sample(w); /* Completion can race the suspend request. */
        if (status == pause) {
            w->paused = 1;
            return ++w->slices < w->bounds.max_slices;
        }
    }
    if (status != SL_IDLE)
        return 0;
    w->paused = w->slices = 0;
    return 1;
}

static enum sl_result advance(sl_writer *w)
{
    uint8_t *image = w->image[w->pair];
    uint8_t *target = image + w->target[w->pair];
    switch (w->phase) {
    case CAPTURE:
    case CONFIRM:
        if (w->phase == CAPTURE)
            memcpy(image + w->index * PAGE, w->page, PAGE);
        else if (memcmp(image + w->index * PAGE, w->page, PAGE))
            return finish(w, SL_FAILED);
        if (++w->index == 2 * PAGES) {
            w->index = 0;
            if (FM1_SLICES_COMPACT || ++w->pair == 2) {
                if (!FM1_SLICES_COMPACT)
                    w->pair = 0;
                if (w->phase == CONFIRM)
                    return w->result = SL_PLAN;
                w->phase = CONFIRM;
            }
        }
        break;
    case ERASE:
        w->phase = BLANK;
        w->index = 0;
        break;
    case BLANK:
        if (!blank(w->page))
            return finish(w, SL_FAILED);
        if (++w->index < PAGES)
            break;
        w->index = 0;
        /* fall through */
    case PAYLOAD:
        do {
            ++w->index;
        } while (w->index < PAGES - 1 && blank(target + w->index * PAGE));
        if (w->index == PAGES - 1) {
            w->phase = PRECOMMIT;
            w->index = 0;
        } else {
            w->phase = PAYLOAD;
        }
        break;
    case PRECOMMIT:
        /* Do not publish a header on top of an incompletely programmed
         * payload. The last page is reserved by the update protocol. */
        if (!w->index ? !blank(w->page) : memcmp(target + w->index * PAGE, w->page, PAGE))
            return finish(w, SL_FAILED);
        if (++w->index == PAGES) {
            w->index = 0;
            w->phase = HEADER;
        }
        break;
    case HEADER:
        w->index = 0;
        w->phase = VERIFY;
        break;
    case VERIFY:
        if (memcmp(image + w->index * PAGE, w->page, PAGE))
            return finish(w, SL_FAILED);
        if (++w->index == 2 * PAGES) {
            w->phase = RECHECK;
            w->index = 0;
        }
        break;
    case RECHECK:
        if (memcmp(target, w->page, PAGE))
            return finish(w, SL_FAILED);
        w->verified |= 1u << w->pair;
        if (w->pair)
            return finish(w, SL_SAVED);
        w->pair = 1;
        w->phase = ERASE;
        break;
    default:
        return w->result = SL_HELD;
    }
    return w->result;
}

static enum sl_result step(sl_writer *w, sl_window window)
{
    const sl_bounds *b = &w->bounds;
    if (!ok(w, SL_CHECK) || window.missed)
        return w->result = SL_HELD;
    if (!w->port.observe) {
        uint32_t delta = window.sequence - w->edge_sequence;
        uint32_t advance_ticks = window.edge - w->last_edge;
        if (w->have_edge && (!delta || delta >= HALF_RANGE || !advance_ticks || advance_ticks >= HALF_RANGE))
            return SL_PENDING;
        w->have_edge = 1;
        w->edge_sequence = window.sequence;
        w->last_edge = window.edge;
    }
    unsigned writing = w->phase == ERASE || w->phase == PAYLOAD || w->phase == HEADER;
    uint32_t q = !writing ? 0 : w->phase == ERASE ? b->erase_quantum : b->program_quantum;
    uint32_t cost = b->overhead + q + (w->phase == ERASE || w->paused ? 0 : b->transfer);
    uint32_t addr = base(w, w->pair) + w->index * PAGE;
    if (writing || w->phase == BLANK || w->phase == PRECOMMIT || w->phase == RECHECK)
        addr += w->target[w->pair];
    if (writing && w->phase != ERASE)
        memcpy(w->page, w->image[w->pair] + (addr - base(w, w->pair)), PAGE);
    uint32_t start = w->port.now(w->port.ctx);
    uint32_t elapsed = start - window.edge;
    uint32_t scan = window.next_scan - start;
    if (w->port.observe) {
        fm1_save_sample s;
        if (w->port.observe(w->port.ctx, &s) != 1) return w->result = SL_HELD;
        switch (fm1_save_offer(&w->gate, &s, cost)) {
        case SW_OFFER: break;
        case SW_WAIT: return SL_PENDING;
        case SW_DEFER:
            if (!w->started && !w->paused) return finish(w, SL_CANCELLED);
            /* No fallback writer can take over a partly committed pair. */
            return w->result = SL_HELD;
        default: return w->result = SL_HELD;
        }
    } else if (elapsed >= b->period || b->period - elapsed < cost + b->guard ||
               scan > b->max_scan_gap || scan < cost + b->guard || cost > b->irq_cap)
        return SL_PENDING;
    if (!ok(w, SL_PARK) || !ok(w, SL_CHECK) || (writing && call(w, SL_AUTHORIZE, addr, NULL) != 1) ||
        w->port.now(w->port.ctx) - start > b->overhead || !ok(w, SL_ENTER) ||
        !transfer(w, addr, writing, q) || !ok(w, SL_CHECK) ||
        call(w, SL_PROBE, w->paused ? (w->phase == ERASE ? SL_ERASE_PAUSED : SL_PROGRAM_PAUSED)
                                     : SL_IDLE, NULL) != 1 ||
        !ok(w, SL_RESTORE) || !ok(w, SL_UNPARK))
        return w->result = SL_HELD;
    uint32_t spent = w->port.now(w->port.ctx) - start;
    if (!spent || spent < q || spent > cost || !ok(w, SL_CHECK))
        return w->result = SL_HELD;
    return w->paused ? SL_PENDING : advance(w);
}

enum sl_result sl_step(sl_writer *w, sl_window window)
{
    if (!w || w->port.observe || w->running || w->result != SL_PENDING)
        return SL_DENIED;
    w->running = 1;
    enum sl_result rc = step(w, window);
    w->running = 0;
    return rc;
}

enum sl_result sl_poll(sl_writer *w)
{
    if (!w || !w->port.observe || w->running || w->result != SL_PENDING)
        return SL_DENIED;
    w->running = 1;
    enum sl_result rc = step(w, (sl_window){0});
    w->running = 0;
    return rc;
}
