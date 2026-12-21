/* SPDX-License-Identifier: GPL-3.0-only */
#include "fixtures/save_nor.h"

static chip f, snapshot, after;
static sl_writer w, checkpoint, completed;
static uint8_t source[PPS_MAX_PAYLOAD], original[N], expected[N];
static uint8_t scratch[PAGE];
static uint32_t source_len;
static int valid(void *ctx, pps_read_at read, void *v, uint32_t n)
{
    uint8_t data[PAGE];
    (void)ctx;
    for (uint32_t off = 0; off < n; off += PAGE) {
        uint32_t amount = n - off > PAGE ? PAGE : n - off;
        if (read(v, off, data, amount) || (!off && data[0] != 0x42))
            return 0;
    }
    return 1;
}

static pps_store store(uint8_t *media)
{
    return (pps_store){.ctx = media, .read = nor_rd, .program = nor_pg, .erase = nor_erase,
                       .role = {1,2,3,4}, .validate = valid};
}

static int src(void *ctx, uint32_t a, void *dst, uint32_t n)
{
    assert(a <= source_len && n <= source_len - a);
    memcpy(dst, (uint8_t *)ctx + a, n);
    return 0;
}

static unsigned generation(uint8_t *media, unsigned slot)
{
    pps_store s = store(media);
    pps_reader r;
    ps_info info;
    int rc = pps_reader_open(&s, slot, &r, scratch);
    if (rc == PS_EMPTY) return 0;
    if (rc == PS_CORRUPT) return UINT32_MAX;
    assert(rc == PS_OK && pps_reader_info(&r, &info) == PS_OK);
    return info.generation;
}

static sl_port port = {
    .ctx=&f, .op=nor_operation, .now=nor_now, .validate=valid, .role={1,2,3,4}
};

static void setup(unsigned slot, unsigned previous, unsigned len)
{
    memset(&f, 0, sizeof f);
    memset(&w, 0, sizeof w);
    f.now = UINT32_MAX - 100;
    f.seq = UINT32_MAX - 3;
    f.status = SL_IDLE;
    f.slot = slot;
    f.target[0] = slot * PAIR + previous % 2 * PS_SECTOR;
    f.target[1] = PS_SLOTS * PAIR + previous % 2 * PS_SECTOR;
    memset(f.data, 0x6e, N);
    memset(f.data + slot * PAIR, 255, PAIR);
    memset(f.data + PS_SLOTS * PAIR, 255, PAIR);
    source_len = len;
    char work[] = {'W', (char)('0'+(slot+1)/10), (char)('0'+(slot+1)%10), 0};
    for (unsigned i = 0; i <= previous; ++i) {
        memset(source, 0xff, sizeof source);
        source[0] = 0x42;
        for (unsigned j = 1; j < len; j++)
            if (j/PAGE != 2) source[j] = (uint8_t)(j+i);
        if (i == previous) {
            memcpy(original, f.data, N);
            memcpy(expected, f.data, N);
        }
        pps_store s = store(i == previous ? expected : f.data);
        assert(pps_save(&s, slot, "TEST", len, src, source, scratch, NULL) == PS_OK);
        assert(pps_save(&s, PS_SLOTS, work, len, src, source, scratch, NULL) == PS_OK);
    }
}

static enum sl_result begin(void)
{
    return sl_begin(&w, &port, &bounds, TOKEN, f.slot, "TEST", source, source_len);
}

static sl_window edge(void)
{
    f.now += bounds.period;
    return (sl_window){++f.seq, f.now - 3900, f.now + 700, 0};
}

static enum sl_result run(void)
{
    unsigned count = 0;
    while (w.result == SL_PENDING || w.result == SL_PLAN) {
        assert(++count <= 500 && !sl_restart_allowed(&w));
        if (w.result == SL_PLAN) sl_plan(&w);
        else sl_step(&w, edge());
    }
    return w.result;
}

static void success_cases(void)
{
    static const unsigned lengths[] = {1, 255, 256, 257, 1500, 3584};
    unsigned count = 0;
    for (unsigned s = 0; s < PS_SLOTS; ++s) {
        for (unsigned g = 0; g < 3; ++g) {
            for (unsigned i = 0; i < sizeof lengths / sizeof lengths[0]; ++i) {
                setup(s, g, lengths[i]);
                f.race = i % 2;
                assert(begin() == SL_PENDING);
                /* Captured source, port and role must be pinned. */
                memset(source, 0, sizeof source);
                port.role[0]++;
                assert(run() == SL_SAVED);
                port.role[0]--;
                assert(!memcmp(f.data, expected, N));
                assert(w.verified == 3 && f.commits == 2 && f.pause_count);
                assert(f.race ? !f.resume_count : f.resume_count > 0);
                assert(sl_restart_allowed(&w) && !f.raw && !f.held && !f.parked);
                assert(generation(f.data, s) == g+1 && generation(f.data, PS_SLOTS) == g+1);
                ++count;
            }
        }
    }
    printf("%u PPS2 named + working images match synchronous saves\n", count);
}

static void policy_cases(void)
{
    setup(3,2,730);
    for (unsigned bit = 1; bit <= SL_PROOFS; bit <<= 1) {
        sl_bounds b = bounds;
        b.proofs ^= bit;
        assert(sl_begin(&w, &port, &b, TOKEN, 3, "A", source, 730) == SL_DENIED);
    }
    sl_bounds b = bounds;
    b.max_scan_gap = 100; /* the real 10 kHz scanner cannot grant this window */
    assert(sl_begin(&w, &port, &b, TOKEN, 3, "A", source, 730) == SL_DENIED);
    b = bounds;
    b.transfer = UINT32_MAX;
    assert(sl_begin(&w, &port, &b, TOKEN, 3, "A", source, 730) == SL_DENIED);
    assert(sl_begin(&w, &port, &bounds, TOKEN, 12, "A", source, 730) == SL_DENIED);
    assert(sl_begin(&w, &port, &bounds, TOKEN, 0, "A", source, 3585) == SL_DENIED);
    assert(sl_begin(&w, &port, &bounds, TOKEN, 0, "", source, 730) == SL_DENIED);
    assert(!f.calls && sl_restart_allowed(&w));
    assert(begin() == SL_PENDING);
    assert(begin() == SL_DENIED);
    sl_window v = edge();
    v.next_scan = f.now + 20;
    assert(sl_step(&w, v) == SL_PENDING && !f.grants);
    v.next_scan = f.now + 700;
    assert(sl_step(&w, v) == SL_PENDING && !f.grants); /* same edge */
    ++v.sequence;
    ++f.seq;
    assert(sl_step(&w, v) == SL_PENDING && !f.grants); /* stale timestamp */
    v = edge();
    v.edge = f.now - bounds.period;
    assert(sl_step(&w, v) == SL_PENDING && !f.grants);
    v = edge();
    v.edge = f.now - bounds.period + 289;
    assert(sl_step(&w, v) == SL_PENDING && !f.grants);
    v = edge();
    v.edge = f.now - bounds.period + 290;
    assert(sl_step(&w, v) == SL_PENDING && f.grants == 1);
    assert(sl_cancel(&w) && !f.held && sl_restart_allowed(&w));
    assert(!memcmp(f.data, original, N));

    setup(7,1,500);
    f.data[PS_SLOTS * PAIR + PS_SECTOR + 999] = 1; /* unknown sibling */
    assert(begin() == SL_PENDING && run() == SL_DENIED && !f.starts);
    setup(0,0,500);
    source[0] = 0;
    assert(begin() == SL_PENDING && run() == SL_DENIED && !f.starts);
    setup(0,2,500);
    f.bad_read = 125;
    assert(begin() == SL_PENDING && run() == SL_FAILED && !f.starts);
    setup(0,2,500);
    f.bad_read = 258; /* working header reread */
    assert(begin() == SL_PENDING && run() == SL_FAILED && f.commits == 2 && w.verified == 1);
    assert(!memcmp(f.data, expected, N)); /* media can be new without an ACK */
    puts("qualification, ownership, stale edges, scan/DMA budget and readback passed");
}

static void contained(void)
{
    assert(w.result == SL_HELD && !sl_restart_allowed(&w));
    unsigned calls = f.calls;
    assert(sl_step(&w, edge()) == SL_DENIED && !sl_cancel(&w) && begin() == SL_DENIED);
    assert(f.calls == calls);
}

static void controller_faults(void)
{
    for (unsigned side = 0; side <= 1; ++side) {
        setup(2,2,700);
        f.fail_at = 1;
        f.fail_after = side;
        assert(begin() == SL_HELD);
        contained();
    }
    setup(2,2,700);
    f.frozen_clock = 1;
    assert(begin() == SL_PENDING);
    sl_window frozen = {1, 0, 600, 0};
    assert(sl_step(&w, frozen) == SL_HELD && !f.starts);
    contained();
    for (int status = SL_ENABLED; status <= SL_PROGRAM_PAUSED; status++) {
        setup(2,2,700);
        f.status = status; /* unknown retained chip state on CPU restart */
        assert(begin() == SL_PENDING && run() == SL_HELD);
        contained();
        assert(f.raw && f.parked && !f.starts);
    }
    for (int failure = 1; failure <= 7; ++failure) {
        setup(2,2,700);
        if (failure == 1) f.bad_pause = 1;
        if (failure == 2) f.bad_pause = 2;
        if (failure == 3) f.false_zero = 1;
        if (failure == 4) f.stall = 1;
        if (failure == 5) f.suspect_resume = 1;
        if (failure == 6) f.overrun = 1;
        if (failure == 7) f.stale_status = 1;
        assert(begin() == SL_PENDING && run() == SL_HELD);
        contained();
        if (failure != 6) assert(f.raw && f.parked);
        if (failure == 4) assert(f.pause_count == bounds.max_slices);
        assert(f.starts <= 1 && !f.commits && !memcmp(f.data, original, N));
    }
    setup(2,2,700);
    assert(begin() == SL_PENDING);
    while (!w.paused) {
        if (w.result == SL_PLAN) sl_plan(&w);
        else assert(sl_step(&w, edge()) == SL_PENDING || w.result == SL_PLAN);
    }
    assert(!sl_cancel(&w));
    for (unsigned k = 0; k < 100; ++k) {
        sl_window v = edge();
        v.next_scan = f.now + 50;
        assert(sl_step(&w, v) == SL_PENDING && !sl_restart_allowed(&w));
    }
    assert(!f.resume_count && f.held);
    sl_window missed = edge();
    missed.missed = 1;
    assert(sl_step(&w, missed) == SL_HELD);
    contained();
    assert(!f.resume_count && f.held);
    for (int damage = 1; damage <= 3; ++damage) {
        setup(2,2,700);
        f.corrupt = damage;
        assert(begin() == SL_PENDING && run() == SL_FAILED);
        assert(w.verified == 0 && f.commits == (damage == 3 ? 1u : 0u));
        assert(generation(f.data, 2) == 2 && generation(f.data, PS_SLOTS) == 2);
    }
    puts("retained command, missed scanner, no progress, suspend/resume and damaged data passed");
}

static void replay_step(sl_window v)
{
    if (w.result == SL_PLAN) sl_plan(&w);
    else if (port.observe) {
        nor_poll_at(&f, v.edge, 3900, 0);
        sl_poll(&w);
    } else sl_step(&w, v);
}

/* Clone each incoming step. Every individual callback can fail before or
 * after the modeled effect, including the last read and releasing the lease. */
static void faults_by_call(void)
{
    unsigned failed = 0, boundaries = 0;
    setup(11,2,PPS_MAX_PAYLOAD);
    assert(begin() == SL_PENDING);
    while (w.result == SL_PENDING || w.result == SL_PLAN) {
        sl_window v = edge();
        snapshot = f;
        checkpoint = w;
        replay_step(v);
        after = f;
        completed = w;
        assert(!sl_restart_allowed(&checkpoint));
        unsigned named = generation(f.data, f.slot), working = generation(f.data, PS_SLOTS);
        assert((named == 2 || named == 3) && (working == 2 || working == 3));
        assert(working != 3 || named == 3);
        for (uint32_t i = snapshot.calls+1; i <= after.calls; ++i) {
            for (unsigned side = 0; side < 2; ++side) {
                f = snapshot;
                w = checkpoint;
                f.fail_at = i;
                f.fail_after = side;
                replay_step(v);
                assert(f.failures == 1 && w.result == SL_HELD && f.calls == i);
                contained();
                assert(!memcmp(f.data, snapshot.data, N) || !memcmp(f.data, after.data, N));
                ++failed;
            }
        }
        f = snapshot;
        w = checkpoint;
        if (w.started) assert(!sl_cancel(&w));
        else assert(sl_cancel(&w) && !memcmp(f.data, original, N));
        f = after;
        w = completed;
        ++boundaries;
    }
    assert(w.result == SL_SAVED && !memcmp(f.data, expected, N));
    printf("%u before/after callback failures contained over %u restart/cancel boundaries\n",
           failed, boundaries);
}

/* Cut each command at first suspension, midway through the affected bytes,
 * at the commit marker and near the end. CPU state is discarded. Only the
 * cold reader is exercised. Warm boot while suspended remains unqualified. */
static void interrupted_media(void)
{
    unsigned cuts = 0;
    for (unsigned prior = 0; prior < 3; ++prior) {
        setup(0, prior, PPS_MAX_PAYLOAD);
        assert(begin() == SL_PENDING);
        unsigned issued = 0;
        while (w.result == SL_PENDING || w.result == SL_PLAN) {
            replay_step(edge());
            if (f.starts == issued) continue;
            ++issued;
            assert(f.starts == issued && w.paused && !sl_restart_allowed(&w));
            unsigned n = f.opcode == SL_ERASE ? PS_SECTOR : PAGE;
            const unsigned points[] = {0, 1, 95, 96, n/2, n-1, n};
            for (unsigned i = 0; i < sizeof points / sizeof points[0]; ++i) {
                uint8_t *image = snapshot.data;
                memcpy(image, f.data, N);
                if (f.opcode == SL_ERASE) memset(image+f.addr, 255, points[i]);
                else memcpy(image+f.addr, f.internal, points[i]);
                unsigned named = generation(image, 0);
                unsigned working = generation(image, PS_SLOTS);
                assert(named == prior || named == prior+1 || (!prior && named == UINT32_MAX));
                assert(working == prior || working == prior+1 || (!prior && working == UINT32_MAX));
                if (f.addr < PAIR) assert(working == prior);
                else assert(named == prior+1);
                if (f.opcode == SL_PROGRAM && !(f.addr % PS_SECTOR)) {
                    unsigned active = f.addr < PAIR ? named : working;
                    assert((active == prior+1) == (points[i] >= 96));
                }
                assert(!memcmp(image+PAIR, original+PAIR, 11*PAIR));
                ++cuts;
            }
        }
        assert(w.result == SL_SAVED && !memcmp(f.data, expected, N));
    }
    printf("%u cut images checked with the PPS2 reader\n", cuts);
}

static void corrupt_each_read(void)
{
    /* Two complete passes over both pairs before mutation, then per
     * destination blank check, precommit, pair readback and header reread. */
    enum { PREFLIGHT = 128, PER_PAIR = 65, READS = PREFLIGHT + 2 * PER_PAIR };
    for (int i = 1; i <= READS; ++i) {
        setup(6, 2, PPS_MAX_PAYLOAD);
        f.bad_read = i;
        assert(begin() == SL_PENDING && run() == SL_FAILED && f.reads >= (unsigned)i);
        if (i <= PREFLIGHT)
            assert(f.starts == 0 && !memcmp(f.data, original, N));
        if (i <= PREFLIGHT + PER_PAIR)
            assert(!w.verified && !memcmp(f.data + PS_SLOTS * PAIR,
                                          original + PS_SLOTS * PAIR, PAIR));
        else
            assert(w.verified == 1 && !memcmp(f.data + 6 * PAIR, expected + 6 * PAIR, PAIR));
    }
    printf("%u corrupted read grants rejected without a false acknowledgement\n", READS);
}

static void deadline_cases(void)
{
    unsigned trials = 0;
    /* Independent signed arithmetic around every modeled poll phase,
     * including exact ties and both sides of a wrapping Timer4 origin. */
    for (unsigned origin = 0; origin < 2; ++origin)
    for (unsigned phase = 0; phase < 5; ++phase)
    for (unsigned age = 0; age < 600; age += 29)
    for (unsigned cost = 47; cost <= 355; cost += 7)
    for (int tie = -1; tie <= 1; ++tie) {
        uint32_t base_tick = origin ? UINT32_MAX - 125000u : 134u;
        int space = (500 - 100 * (int)phase - 10) * 24 - (int)age * 4;
        int need = ((int)cost + 55 + 35) * 24;
        int elapsed = space - need + tie;
        fm1_save_window gate = {0};
        fm1_save_sample s = {.edge=base_tick, .sequence=9, .current_sequence=9,
            .poll=base_tick+4000u*24, .phase=(uint8_t)phase, .timer_age=(uint16_t)age};
        s.now = s.poll + (uint32_t)elapsed;
        int accepted = cost + 55 < 400 && elapsed > 0 && tie < 0;
        assert((fm1_save_offer(&gate,&s,cost)==SW_OFFER)==accepted);
        ++trials;
    }
    for (unsigned tie = 0; tie < 3; ++tie) {
        fm1_save_window gate = {0};
        fm1_save_sample s = {.edge=UINT32_MAX-550u, .sequence=1, .current_sequence=1};
        s.now = s.edge + (5400u - 290u - 90u) * 24u - 1u + tie;
        s.poll = s.now - 24u;
        assert((fm1_save_offer(&gate,&s,290)==SW_OFFER)==(tie==0));
    }
    printf("%u phase/age/rollover comparisons and three audio boundary checks passed\n",trials);
}

static void scheduled_faults(void)
{
    assert(port.observe);
    setup(2,2,700);
    assert(begin()==SL_PENDING);
    nor_poll_at(&f, 700, 3900, 4);
    assert(sl_poll(&w)==SL_PENDING && !f.grants);
    nor_poll_at(&f, 700, 4000, 0);
    assert(sl_poll(&w)==SL_PENDING && f.grants==1);
    nor_poll_at(&f, 700, 4500, 0);
    assert(sl_poll(&w)==SL_PENDING && f.grants==1);
    ++f.seq;
    nor_poll_at(&f, 700 + bounds.period, 3900, 0);
    f.timing.current_sequence--;
    assert(sl_poll(&w)==SL_PENDING && f.grants==1);
    assert(sl_cancel(&w));

    for (int started=0; started<2; ++started) {
        setup(2,2,700);
        assert(begin()==SL_PENDING);
        if (started) {
            while (!w.paused) {
                assert(w.result==SL_PENDING || w.result==SL_PLAN);
                replay_step(edge());
            }
        }
        unsigned prior = f.grants;
        for (unsigned j=0; j<=SW_MAX_SKIPS; ++j) {
            sl_window v=edge();
            nor_poll_at(&f,v.edge,3900,0);
            f.timing.blocked=1;
            sl_poll(&w);
            if (j<SW_MAX_SKIPS) assert(w.result==SL_PENDING);
        }
        assert(f.grants==prior && w.gate.stage==SW_DEFER && !memcmp(f.data,original,N));
        if (started) {
            contained();
            assert(w.paused && f.held && !f.resume_count);
        } else assert(w.result==SL_CANCELLED && !f.held && sl_restart_allowed(&w));
    }

    for (unsigned fault=0; fault<7; ++fault) {
        setup(2,2,700);
        assert(begin()==SL_PENDING);
        nor_poll_at(&f,123,3900,0);
        switch (fault) {
        case 0: f.park_delay=12; break; /* 6 + 12 ties the park deadline */
        case 1: f.resume_delay=7; break;
        case 2: f.bad_witness=1; break;
        case 3: f.poll_lost=1; break;
        case 4: f.stall_clock=f.now; break;
        case 5: f.overrun=1; break;
        case 6: f.enter_delay=86; break;
        }
        sl_poll(&w);
        if (fault==5) {
            while (w.result==SL_PENDING || w.result==SL_PLAN) replay_step(edge());
            assert(f.starts==1 && f.raw && f.parked && !f.pause_count);
        }
        contained();
        if (fault==0 || fault==4) assert(!f.raw && f.parked && !f.reads);
        if (fault==2 || fault==3) assert(f.raw && f.parked);
        if (fault==3) assert(!f.reads);
        if (fault==6) assert(f.raw && f.parked && !f.reads && !f.starts);
        assert(!memcmp(f.data,original,N) && sl_poll(&w)==SL_DENIED);
    }
    puts("deadline gate: same-half retries, starvation, late worker, missing witness, clock and expiry passed");
}

int main(void)
{
    success_cases();
    policy_cases();
    controller_faults();
    faults_by_call();
    interrupted_media();
    corrupt_each_read();
    port.observe = nor_observe;
    deadline_cases();
    scheduled_faults();
    faults_by_call();
    interrupted_media();
    printf("host state %zu bytes, no device adapter\n", sizeof(sl_writer));
    return 0;
}
