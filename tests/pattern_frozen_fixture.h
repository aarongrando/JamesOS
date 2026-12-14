/* Included by the interrupted-save runner, using the real bank, session,
 * fixed runtime and simulated NOR. No extra project-sized allocation in
 * the firmware: these two arrays model the independent LCD and load loans. */
#include "pattern_frozen.h"
static br_frozen_save snap;
static volatile uint32_t capture_blocks;
static unsigned interruptions;
static char frozen_slot_name[PS_NAME_BYTES] = "PATTERN";
static int interrupt_capture(uint8_t *out, size_t n) {
    assert(n==FM1_PROJECT_SESSION);
    memset(out,0xcc,n);
    assert(br_capture_prefix(out)==out+FM1_V8_SESSION_PREFIX);
    if (interruptions) {
        --interruptions;
        ++capture_blocks;
        ++br_bpm;
    }
    return 1;
}
static int capture_now(size_t size) {
    return br_frozen_capture(&snap, 0, &adapter, adapter_arena, size, &owner_live,
                             adapter_session, adapter_previous, &capture_blocks, interrupt_capture);
}
static int frozen_begin(void *ctx, int mode, fm1_project_adapter **a,
                        const fm1_project_adapter_ops **o, uint32_t *token,
                        br_pattern_park_io **park, size_t *capacity) {
    int rc=port_begin(ctx,mode,a,o,token,park,capacity);
    if (rc==1 && snap.committing) {
        (*a)->work->arena_capacity=(*a)->arena_capacity=4096;
        assert(!br_frozen_stage(&snap,*a,0,4096));
        assert(br_frozen_stage(&snap,*a,adapter_stage,4096));
    }
    return rc;
}
static int commit_snapshot(fm1_fixed_runtime_port *port) {
    assert(port->begin==frozen_begin && snap.slot_plus_one==1);
    snap.committing=1;
    runtime.frozen_name=frozen_slot_name;
    int rc=fm1_fixed_bridge_save(&runtime.bridge,0,frozen_slot_name);
    runtime.frozen_name=0;
    memset(&snap,0,sizeof snap);
    return rc;
}
static void check_frozen(fm1_fixed_runtime_port port) {
    port.begin=frozen_begin;
    port.fixed_partition_auto=1;
    for (unsigned scenario=0; scenario<5; ++scenario) {
        init_runtime_fixture();
        assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);
        if (scenario!=1)
            assert(fm1_fixed_bridge_save(&runtime.bridge,0,scenario==2?"RENAMED":"PATTERN")==PFS_OK);
        if (scenario==3) memset(pair_flash,0x2a,8192);
        if (scenario==4) memset(pair_flash+24*4096,0x2a,8192);
        memcpy(pair_before,pair_flash,sizeof pair_flash);
        unsigned reads=pair_read_calls;
        br_bpm=101;
        quiet=0;
        interruptions=2;
        capture_blocks=UINT32_MAX;
        assert(capture_now(4096)==FM1_PROJECT_BUSY && !snap.slot_plus_one);
        if (source.used & (source.used-1))
            assert(capture_now(0)==PFS_FULL && !snap.slot_plus_one);
        interruptions=1;
        assert(capture_now(4096)==PFS_OK && br_bpm==104);
        assert(capture_now(4096)==FM1_PROJECT_BUSY);
        assert(pair_read_calls==reads && !memcmp(pair_before,pair_flash,sizeof pair_flash));
        assert(br_capture(&session) && !memcmp(adapter_session,&session,FM1_V8_SESSION_PREFIX));
        for (unsigned k=FM1_V8_SESSION_PREFIX;k<FM1_PROJECT_SESSION;k++)
            assert(adapter_session[k]==0xcc);
        quiet=1;
        /* Change tempo, steps and the active pattern, and overwrite the
         * transient owner scratch to expose any remaining live references. */
        br_bpm=88;
        br_part[0].step[0]=BR_NOTE_STEP(51,71);
        unsigned next=(source.active+1)%FM1_PATTERN_COUNT;
        assert(br_ps_select(next));
        assert(!br_pattern_snapshot_capture(&cmp_a));
        assert(br_capture(&target_factory));
        int rc=commit_snapshot(&port);
        assert(br_bpm==88 && br_ps_state.active==next && !realpark.fenced);
        assert(!br_pattern_snapshot_capture(&cmp_b) && !memcmp(&cmp_a,&cmp_b,sizeof cmp_a));
        assert(br_capture(&restored) && !memcmp(&target_factory,&restored,sizeof restored));
        if (scenario) {
            assert(rc!=PFS_OK && !memcmp(pair_before,pair_flash,sizeof pair_flash));
            continue;
        }
        assert(rc==PFS_OK);
        verify_saved(0,873);
        verify_saved(12,874);
        assert(fm1_fixed_bridge_recover(&runtime.bridge)==PFS_OK && br_bpm==104);
        assert(br_ps_state.active==source.active);
    }
    puts("Frozen save: interrupt retry, later edits and switch, destination checks and both copies passed");
}

/* Every possible STOP boundary, including no time to prepare. A cancelled
 * transaction must not carry a cursor into a subsequent save. */
static void check_frozen_slices(fm1_fixed_runtime_port port) {
    _Static_assert(BR_V17_PATTERN_BLOCK_COUNT == FM1_PROJECT_PATTERN_BLOCKS, "session blocks");
    port.begin=frozen_begin;
    port.fixed_partition_auto=1;
    for (unsigned stop=0; stop<=FM1_PROJECT_PATTERN_BLOCKS; ++stop) {
        init_runtime_fixture();
        assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);
        assert(fm1_fixed_bridge_save(&runtime.bridge,0,frozen_slot_name)==PFS_OK);
        quiet=0;
        unsigned reads=pair_read_calls, writes=raw_writes, erases=raw_erases;
        assert(capture_now(4096)==PFS_OK);
        assert(br_frozen_prepare(&snap,adapter_session,adapter_previous));
        snap.slot_plus_one=0;
        assert(!br_frozen_prepare(&snap,adapter_session,adapter_previous));
        br_bpm=108;
        assert(br_capture(&session));
        assert(capture_now(4096)==PFS_OK && !snap.prepared);
        br_bpm=91;
        br_part[0].step[4]=BR_NOTE_STEP(42,87);
        br_seq_kit_pitch[11][2]=74;
        unsigned at=FM1_V8_SESSION_PREFIX;
        for (unsigned b=0; b<stop; ++b) {
            const br_v17_pattern_block_t *k=&br_v17_pattern_blocks[b];
            assert(k->bytes<=512 && k->bytes/k->elem<=256);
            ++capture_blocks;
            assert(br_frozen_prepare(&snap,adapter_session,adapter_previous));
            at+=k->bytes;
            assert(snap.prepared==b+1 && !memcmp(&session,adapter_session,at));
            for (unsigned i=at; i<FM1_PROJECT_SESSION; ++i) assert(adapter_session[i]==0xcc);
        }
        if (stop==FM1_PROJECT_PATTERN_BLOCKS) {
            assert(at==FM1_PROJECT_SESSION);
            assert(!br_frozen_prepare(&snap,adapter_session,adapter_previous));
        }
        assert(reads==pair_read_calls && writes==raw_writes && erases==raw_erases);
        quiet=1;
        assert(commit_snapshot(&port)==PFS_OK && br_bpm==91);
        verify_saved(0,881);
        verify_saved(12,882);
    }
    /* Compare independently packed live bytes to the split and contiguous
     * encoders. Include invalid raw edit values that must be clamped. */
    uint32_t seed=37;
    for (unsigned trial=0; trial<100; ++trial) {
        for (unsigned i=0; i<sizeof cmp_a; ++i) {
            seed=1664525u*seed+1013904223u;
            ((uint8_t *)&cmp_a)[i]=(uint8_t)(seed>>24);
        }
        assert(!br_pattern_snapshot_apply(&cmp_a));
        br_v17_capture_pattern(session.b+FM1_V8_SESSION_PREFIX);
        assert(fm1_project_pattern_pack(&cmp_a,adapter_session));
        assert(!memcmp(adapter_session+FM1_V8_SESSION_PREFIX,session.b+FM1_V8_SESSION_PREFIX,
                       FM1_PROJECT_SESSION-FM1_V8_SESSION_PREFIX));
        br_v17_pattern_bytes_fix(session.b+FM1_V8_SESSION_PREFIX);
        assert(capture_now(4096)==PFS_OK);
        for (unsigned i=0; i<FM1_PROJECT_PATTERN_BLOCKS; ++i)
            assert(br_frozen_prepare(&snap,adapter_session,adapter_previous));
        assert(!memcmp(adapter_session+FM1_V8_SESSION_PREFIX,session.b+FM1_V8_SESSION_PREFIX,
                       FM1_PROJECT_SESSION-FM1_V8_SESSION_PREFIX));
        snap.slot_plus_one=0;
    }
    memset(&snap,0,sizeof snap);
    puts("Frozen preparation: 12 STOP boundaries, cancellation, no I/O and 100 wire comparisons passed");
}
