/* Host simulation: real v4 runtime across interrupted named/working saves. */
#define FM1_CUT_FIXTURE 1
#include "test_pattern_fixed_runtime.c"
/* Model the device staging arena and the exact inactive record limit. */
static size_t stage_bytes, work_bytes;
static int limited_begin(void *ctx, int mode, fm1_project_adapter **a,
                         const fm1_project_adapter_ops **ops_out, uint32_t *token,
                         br_pattern_park_io **park, size_t *capacity) {
    int rc = port_begin(ctx, mode, a, ops_out, token, park, capacity);
    if (rc == 1) {
        (*a)->arena_capacity = stage_bytes;
        if (stage_bytes > work_bytes)
            (*a)->work->arena = adapter_stage;
        (*a)->work->arena_capacity = work_bytes;
    }
    return rc;
}

static void check_stage_limit(fm1_fixed_runtime_port *port) {
    port->begin = limited_begin;
    port->fixed_partition_auto = 1;
    for (unsigned trial = 0; trial < 4; ++trial) {
        unsigned foreign = trial & 1u, shared = trial >> 1;
        init_runtime_fixture();
        /* The outer codec compresses both identical and almost identical
         * records. Only exact matches may share the load arena. */
        assert(br_pattern_bank_init(&source, source_arena, sizeof source_arena) == BR_BANK_OK);
        assert(!br_pattern_snapshot_blank(&src_work));
        unsigned seed = 17;
        for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) {
            src_work.length[p] = BR_STEPS;
            for (unsigned j = 0; j < BR_STEPS; ++j) {
                seed = seed * 1664525u + 1013904223u;
                if (seed & 3u)
                    src_work.step[p][j] = BR_NOTE_STEP(36 + (seed >> 26), 64 + ((seed >> 18) & 63));
            }
        }
        size_t logical = 0;
        for (unsigned i = 1; i < FM1_PATTERN_COUNT && source.size <= 4096; ++i) {
            if (!shared)
                src_work.step[0][0] = BR_NOTE_STEP(48 + i, 80);
            assert(br_pattern_bank_paste(&source, i, &src_live, &src_work, enc, sizeof enc) == BR_BANK_OK);
            logical += source.length[i];
        }
        fm1_pattern_song_init(&src_song);
        src_song.used = source.used;
        assert(br_ps_host_adopt_copy(&source, &src_live, &src_song));
        size_t need = source.size;
        assert(logical > 4096 && need <= sizeof adapter_arena);
        assert(shared ? need * 10 == logical : need == logical);
        if (!foreign)
            printf("inactive patterns, shared %u, logical %zu bytes, staged %zu bytes\n",
                   shared, logical, need);
        assert(fm1_fixed_runtime_bind(&runtime, port) == PFS_OK);
        if (foreign)
            pair_flash[31] = 0x42;
        memcpy(pair_before, pair_flash, sizeof pair_flash);
        for (unsigned k = shared; k < 3; ++k) {
            stage_bytes = k == 0 ? 4096 : need - (k != 1);
            work_bytes = k == 0 ? 4096 : need - (k != 2);
            int rc = fm1_fixed_bridge_save(&runtime.bridge, 0, "PATTERN");
            assert(rc == PFS_FULL && !runtime.bridge.fault && !realpark.fenced);
            assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
            assert(selected_slot == -1);
        }
        /* The press-time copy retains sharing and drops the clipboard. */
        if (shared) {
            br_pattern_bank snapshot;
            fm1_pattern_song arrangement;
            assert(br_ps_freeze_bank(&snapshot, &arrangement, adapter_stage, need) == BR_BANK_OK);
            assert(snapshot.size == need && snapshot.used == source.used);
            assert(br_pattern_bank_verify(&snapshot) == BR_BANK_OK);
        }
        stage_bytes = work_bytes = need;
        assert(fm1_fixed_bridge_save(&runtime.bridge, 0, "PATTERN") == PFS_OK);
        assert(selected_slot == 0);
        assert(fm1_fixed_bridge_load(&runtime.bridge, 0) == PFS_OK);
        br_pattern_bank view;
        fm1_pattern_song song;
        assert(br_ps_host_export(&view, &dst_live, &song));
        assert(view.used == source.used && view.size == need && view.active == source.active);
        for (unsigned i = 1; i < FM1_PATTERN_COUNT; ++i)
            if (source.used & (1u << i)) {
                assert(br_pattern_bank_copy(&view, i, &dst_live, &cmp_a) == BR_BANK_OK);
                assert(br_pattern_bank_copy(&source, i, &src_live, &cmp_b) == BR_BANK_OK);
                assert(!memcmp(&cmp_a, &cmp_b, sizeof cmp_a));
            }
    }
    port->begin = port_begin;
    port->fixed_partition_auto = 0;
}

#include "pattern_frozen_fixture.h"
#include "pattern_sliced_fixture.h"
int main(void){
 static const int cuts[]={0,1,127,255,256,511,512,767,768,1023,1024,1279,1280,1535,1536,1791,1792,2047,2048,2303,2304,2559,2560,2815,2816,3071,3072,3327,3328,3583,3584,3839,3840,4095,4096,4608,5120,6144,7168,8192};
 br_session_t old_session,new_session,recovered_session;
 fm1_fixed_runtime_port port={0};port.begin=port_begin;port.set_mode=port_mode;port.end=port_end;port.fence=port_fence;port.faulted=port_faulted;port.pair_state=port_state;port.certificate=port_cert;port.activate=port_activate;port.commit_slot=port_slot;port.role[0]=1;port.role[1]=2;port.role[2]=3;port.role[3]=4;port.named_slots=12;mutable_port=&port;
 check_stage_limit(&port);
 check_frozen(port);
 check_frozen_slices(port);
 check_sliced_project(port);
 for(unsigned frozen=0;frozen<=1;frozen++) for(unsigned i=0;i<sizeof cuts/sizeof cuts[0];i++){
  port.begin=frozen?frozen_begin:port_begin;
  init_runtime_fixture();assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);
  assert(fm1_fixed_bridge_save(&runtime.bridge,0,"PATTERN")==PFS_OK);
  unsigned oldtempo=br_bpm;assert(br_capture(&old_session));memcpy(pair_before,pair_flash,sizeof pair_flash);br_bpm=oldtempo==111?112:111;assert(br_capture(&new_session));
  if(frozen){assert(capture_now(4096)==PFS_OK);br_bpm=94;}
  pair_budget=cuts[i];int rc=frozen?commit_snapshot(&port):fm1_fixed_bridge_save(&runtime.bridge,0,"PATTERN");pair_budget=-1;
  assert(rc==PFS_OK || rc==FM1_PROJECT_WORKING_FAILED || rc==PFS_IO || rc==FM1_PROJECT_ROLLBACK_FAILED);
  assert(!memcmp(pair_flash+2u*PS_SECTOR,pair_before+2u*PS_SECTOR,22u*PS_SECTOR));
  /* Model volatile runtime reset at power-on; preserve all flash bytes. */
  memset(&realpark,0,sizeof realpark);memset(&runtime,0,sizeof runtime);
  assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);br_bpm=45;
  assert(fm1_fixed_bridge_recover(&runtime.bridge)==PFS_OK);
  assert(br_capture(&recovered_session));
  assert(!memcmp(&recovered_session,&old_session,sizeof old_session)||!memcmp(&recovered_session,&new_session,sizeof new_session));
  assert(br_pattern_snapshot_capture(&cmp_a)==0&&!memcmp(&cmp_a,&src_live,sizeof cmp_a));
  assert(br_bpm==oldtempo || br_bpm==111);if(rc==PFS_OK)assert(br_bpm==111);
 }
 /* Full-partition restore on simulated NOR only, then real runtime recovery. */
 init_runtime_fixture();assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);
 assert(fm1_fixed_bridge_save(&runtime.bridge,0,"PATTERN")==PFS_OK);
 { unsigned savedtempo=br_bpm;memcpy(pair_before,pair_flash,sizeof pair_flash);
   memset(pair_flash,255,sizeof pair_flash);memcpy(pair_flash,pair_before,sizeof pair_flash);
   memset(&realpark,0,sizeof realpark);memset(&runtime,0,sizeof runtime);
   assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);br_bpm=45;
   assert(fm1_fixed_bridge_recover(&runtime.bridge)==PFS_OK && br_bpm==savedtempo);
   assert(!memcmp(pair_flash,pair_before,sizeof pair_flash));
   verify_saved(0,777);verify_saved(12,778); }
 printf("PASS: full simulated partition restore and %zu interrupted-save cut points each for normal and frozen saves; other 11 projects unchanged; working recovery old or complete new\n",sizeof cuts/sizeof cuts[0]);
}
