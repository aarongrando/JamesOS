/* SPDX-License-Identifier: GPL-3.0-only */
/* Executable host NOR fixture. No device status-bit encodings. */
#ifndef FM1_SAVE_NOR_FIXTURE_H
#define FM1_SAVE_NOR_FIXTURE_H
#include "save_slices.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { PAGE = 256, PAIR = 8192, N = PAIR * PS_TOTAL_SLOTS, TOKEN = 1027 };
typedef struct {
    uint8_t data[N], internal[PAGE];
    uint32_t now, seq, slot, target[2], addr, remain, opcode, auth;
    uint32_t calls, fail_at, fail_after, failures;
    unsigned starts, commits, reads, grants, pause_count, resume_count;
    int status, held, parked, raw, race, stall, bad_pause, false_zero;
    int corrupt, bad_read, overrun, suspect_resume, frozen_clock, stale_status;
    fm1_save_sample timing;
    unsigned park_delay, resume_delay, enter_delay, stall_clock, bad_witness, poll_lost;
} chip;

static const sl_bounds bounds = {
    SL_PROOFS, 5805, 800, 450, 60, 90, 140, 200, 100, 12
};

static int nor_rd(void *ctx, uint32_t a, void *dst, uint32_t n)
{
    assert(a <= N && n <= N - a);
    memcpy(dst, (uint8_t *)ctx + a, n);
    return 0;
}

static int nor_pg(void *ctx, uint32_t a, const void *src, uint32_t n)
{
    assert(n == PAGE && !(a % PAGE) && a <= N - n);
    memcpy((uint8_t *)ctx + a, src, n);
    return 0;
}

static int nor_erase(void *ctx, uint32_t a)
{
    assert(a % PS_SECTOR == 0 && a <= N - PS_SECTOR);
    memset((uint8_t *)ctx + a, 255, PS_SECTOR);
    return 0;
}

static uint32_t nor_now(void *ctx)
{
    return ((chip *)ctx)->frozen_clock ? 1 : ((chip *)ctx)->now;
}

/* Synthetic Timer4 wraps independently of the microsecond transfer clock. */
static int nor_observe(void *ctx, fm1_save_sample *sample)
{
    chip *c = ctx;
    *sample = c->timing;
    sample->now = (c->stall_clock ? c->stall_clock : c->now) * SW_US;
    if (c->poll_lost && c->raw) sample->current_sequence++;
    return 1;
}

static void nor_poll_at(chip *c, uint32_t edge, unsigned offset, unsigned phase)
{
    c->now = edge + offset + 40;
    c->timing = (fm1_save_sample){.edge = edge * SW_US, .sequence = c->seq,
        .current_sequence = c->seq, .poll = (edge + offset) * SW_US,
        .timer_age = 60, .phase = (uint8_t)phase};
}

static void nor_finish_command(chip *c)
{
    assert(c->status == SL_BUSY);
    if (c->opcode == SL_ERASE) {
        nor_erase(c->data, c->addr);
        if (c->corrupt == 1) c->data[c->addr + PS_SECTOR - 1] = 0;
    } else {
        nor_pg(c->data, c->addr, c->internal, PAGE);
        if (!(c->addr % PS_SECTOR)) {
            ++c->commits;
            if (c->corrupt == 3) c->data[c->addr + 92] ^= 1;
        } else if (c->corrupt == 2) {
            c->data[c->addr] ^= 1;
        }
    }
    c->status = SL_IDLE;
    c->remain = 0;
}

static int nor_emulate(chip *c, enum sl_action action, uint32_t arg, uint8_t *page)
{
    if (action == SL_CLAIM) {
        assert(!c->held);
        c->held = 1;
        return 1;
    }
    assert(c->held);
    if (action == SL_CHECK) return 1;
    if (action == SL_RELEASE) {
        assert(!c->parked && !c->raw && c->status == SL_IDLE);
        c->held = 0;
        return 1;
    }
    if (action == SL_PARK) {
        assert(!c->parked && !c->raw);
        c->parked = 1;
        ++c->grants;
        c->now += 6 + c->park_delay;
        return 1;
    }
    assert(c->parked);
    if (action == SL_AUTHORIZE) {
        unsigned side = arg / PAIR == PS_SLOTS;
        assert(!c->raw && (side || arg / PAIR == c->slot));
        assert(arg >= c->target[side] && arg - c->target[side] < PS_SECTOR - PAGE);
        assert(arg % PAGE == 0);
        if (side) assert(c->commits == 1 || c->commits == 2);
        c->auth = arg;
        return 1;
    }
    if (action == SL_ENTER) {
        assert(!c->raw);
        c->raw = 1;
        c->now += 3 + c->enter_delay;
        return 1;
    }
    if (action == SL_UNPARK) {
        assert(!c->raw);
        c->parked = 0;
        c->now += 5 + c->resume_delay;
        return 1;
    }
    assert(c->raw);
    switch (action) {
    case SL_PROBE:
        if (c->bad_witness) return 0;
        return c->status == (int)arg && c->status != SL_BUSY && c->status != SL_ENABLED;
    case SL_RESTORE:
        assert(c->status == SL_IDLE || c->status == SL_ERASE_PAUSED ||
               c->status == SL_PROGRAM_PAUSED);
        c->raw = 0;
        c->now += 3;
        return 1;
    case SL_STATUS:
        c->now++;
        if (c->false_zero) return 0; /* driver reports untrusted sample */
        if (c->stale_status && c->status == SL_BUSY) return SL_IDLE;
        return c->status;
    case SL_READ:
        assert(c->status == SL_IDLE && arg % PAGE == 0);
        assert(arg / PAIR == PS_SLOTS || arg / PAIR == c->slot);
        nor_rd(c->data, arg, page, PAGE);
        ++c->reads;
        if (c->bad_read && c->reads == (unsigned)c->bad_read) page[0] ^= 1;
        c->now += 100;
        return 1;
    case SL_WREN:
        assert(c->status == SL_IDLE);
        c->status = SL_ENABLED;
        return 1;
    case SL_ERASE:
    case SL_PROGRAM:
        assert(c->status == SL_ENABLED && arg == c->auth);
        c->status = SL_BUSY;
        c->addr = arg;
        c->opcode = action;
        ++c->starts;
        if (action == SL_ERASE) {
            assert(arg % PS_SECTOR == 0 && !page);
            c->remain = 610;
        } else {
            for (unsigned i = 0; i < PAGE; ++i) assert(c->data[arg+i] == 255);
            memcpy(c->internal, page, PAGE);
            c->remain = 230;
            c->now += 100;
        }
        return 1;
    case SL_RESUME:
        assert(c->status == SL_ERASE_PAUSED || c->status == SL_PROGRAM_PAUSED);
        assert(c->addr == c->auth);
        if (!c->suspect_resume) c->status = SL_BUSY;
        ++c->resume_count;
        return 1;
    case SL_ADVANCE:
        assert(arg == (c->opcode == SL_ERASE ? bounds.erase_quantum : bounds.program_quantum));
        c->now += arg;
        if (c->overrun) c->now += 500;
        if (c->suspect_resume && c->status != SL_BUSY) return 1;
        assert(c->status == SL_BUSY);
        if (!c->stall) {
            if (c->remain <= arg) nor_finish_command(c);
            else c->remain -= arg;
        }
        return 1;
    case SL_PAUSE:
        assert(c->status == SL_BUSY);
        ++c->pause_count;
        if (c->race) nor_finish_command(c);
        else if (c->bad_pause == 1) return 1; /* stays busy */
        else if (c->bad_pause == 2) c->status = SL_PROGRAM_PAUSED;
        else c->status = c->opcode == SL_ERASE ? SL_ERASE_PAUSED : SL_PROGRAM_PAUSED;
        return 1;
    default:
        assert(0);
        return 0;
    }
}

static int nor_operation(void *ctx, enum sl_action action, uint32_t token, uint32_t arg, uint8_t *page)
{
    chip *c = ctx;
    assert(token == TOKEN && !c->failures);
    unsigned n = ++c->calls;
    if (n == c->fail_at && !c->fail_after) {
        ++c->failures;
        return -1;
    }
    int rc = nor_emulate(c, action, arg, page);
    if (n == c->fail_at) {
        ++c->failures;
        return -1;
    }
    return rc;
}

#endif
