#define FM1_CUT_FIXTURE 1
#include "test_pattern_fixed_runtime.c"
#include "pattern_codec_source.h"
#include "project_restore_info.h"
static void check_restore_info(void) {
    const uint8_t query[] = {2u, 3u};
    const uint8_t expected[] = {'P', 'E', 'X', 2, 7, 23, 3};
    uint8_t reply[8] = {0};
    uint32_t length = 0;
    assert(fm1_project_restore_info(NULL, 0, reply, &length));
    assert(length == 4u && !memcmp(reply, "PEX\1", 4u) && !reply[4]);
    assert(fm1_project_restore_info(query, 1, reply, &length));
    assert(length == sizeof expected && !memcmp(reply, expected, length) && !reply[7]);
    assert(reply[4] < FM1_PROJECT_COMPACT_VERSION);
    assert(!fm1_project_restore_info(query, 2, reply, &length));
    assert(!fm1_project_restore_info(query + 1, 1, reply, &length));
    assert(!fm1_project_restore_info(NULL, 1, reply, &length));
}
static uint8_t upload[PPS_MAX_PAYLOAD];
static br_session_t before_import;
static fm1_fixed_runtime_port port;
static int import_may_erase(void *ctx,uint32_t off) {(void)ctx;return pps_owner_may_erase(&runtime.owner[0],off)||pps_owner_may_erase(&runtime.owner[1],off);}
static void setup(void) {
 memset(&port,0,sizeof port); port.begin=port_begin;port.set_mode=port_mode;port.end=port_end;port.fence=port_fence;port.faulted=port_faulted;port.pair_state=port_state;port.certificate=port_cert;port.activate=port_activate;port.commit_slot=port_slot;port.role[0]=1;port.role[1]=2;port.role[2]=3;port.role[3]=4;port.named_slots=12;port.fixed_partition_auto=1;mutable_port=&port;
 memset(&realpark,0,sizeof realpark);init_runtime_fixture();parkops.may_erase=import_may_erase;assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);assert(fm1_fixed_bridge_save(&runtime.bridge,0,"OLD")==PFS_OK);
}
/* Exercise the actual SAVE staging path. The loan must end before the first
 * pair scan. On return the source must still work with all scratch poisoned. */
static void check_crc_buffer(void) {
    static uint8_t loan[PPS_MAX_PAYLOAD + 2], expected[PPS_MAX_PAYLOAD];
    const size_t sizes[] = {5, 255, 256, 512, PPS_MAX_PAYLOAD};
    fm1_project_source other;
    size_t n, len;
    setup();
    assert(fm1_codec_source_fit(fm1_project_source_read, &stream, stream.total,
                                expected, sizeof expected, &n) == FM1_CODEC_OK);
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        memset(loan, 0x73, sizeof loan);
        assert(fm1_project_source_init_buffered(&other, session.b, &source, &src_live, &src_song,
                valid, NULL, &work, FM1_PROJECT_ENVELOPE_VERSION, loan + 1, sizes[i]) == FM1_PROJECT_OK);
        assert(loan[0] == 0x73 && loan[1 + sizes[i]] == 0x73);
        assert(other.direct == stream.direct && other.total == stream.total);
        memset(loan, 0xca, sizeof loan);
        assert(fm1_codec_source_fit(fm1_project_source_read, &other, other.total, upload,
                                    sizeof upload, &len) == FM1_CODEC_OK);
        assert(len == n && !memcmp(upload, expected, n));
    }
    assert(fm1_project_source_init_buffered(&other, session.b, &source, &src_live, &src_song,
            valid, NULL, &work, FM1_PROJECT_ENVELOPE_VERSION, loan, 4) == FM1_PROJECT_INVALID);
    assert(fm1_project_source_init_buffered(&other, session.b, &source, &src_live, &src_song,
            valid, NULL, &work, FM1_PROJECT_ENVELOPE_VERSION, NULL, sizeof loan) == FM1_PROJECT_INVALID);
}
static int overlapping_begin(void *ctx, int mode, fm1_project_adapter **a,
                             const fm1_project_adapter_ops **o, uint32_t *token,
                             br_pattern_park_io **park, size_t *cap) {
    int rc = port_begin(ctx, mode, a, o, token, park, cap);
    if (rc == 1) (*a)->sector = (uint8_t *)(*a)->live;
    return rc;
}
static void check_crc_alias(void) {
    setup();
    memset(&runtime, 0, sizeof runtime);
    port.begin = overlapping_begin;
    assert(fm1_fixed_runtime_bind(&runtime, &port) == PFS_OK);
    memcpy(pair_before, pair_flash, sizeof pair_flash);
    assert(fm1_fixed_bridge_save(&runtime.bridge, 0, "ALIAS") != PFS_OK);
    assert(!memcmp(pair_flash, pair_before, sizeof pair_flash));
    assert(!memcmp(&adapter_live, &src_live, sizeof src_live) && !realpark.fenced);
}
/* Three new patterns push a six-pattern song over the outer byte limit.
 * Import must be followed by a real LOAD, which re-encodes the working copy. */
static void check_retry(void) {
    static uint8_t saved[PPS_MAX_PAYLOAD];
    uint32_t length;
    size_t ordinary, packed;
    char name[PS_NAME_BYTES];
    unsigned seed = 42;
    setup();
    for (unsigned i = 6; i < 9; ++i) {
        assert(!(source.used & (1u << i)));
        assert(!br_pattern_snapshot_blank(&src_work));
        for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p) {
            src_work.length[p] = BR_STEPS;
            for (unsigned j = 0; j < BR_STEPS; ++j) {
                seed = seed * 1664525u + 1013904223u;
                if (seed & (i == 8 ? 3u : 2u))
                    src_work.step[p][j] = BR_NOTE_STEP(36 + (seed >> 26), 64 + ((seed >> 18) & 63));
            }
        }
        assert(br_pattern_bank_paste(&source, i, &src_live, &src_work, enc, sizeof enc) == BR_BANK_OK);
    }
    src_song.used = source.used;
    assert(source.size <= 4096);
    assert(fm1_project_source_init(&stream, (uint8_t *)&session, &source, &src_live,
                                   &src_song, valid, 0, &work) == FM1_PROJECT_OK);
    assert(fm1_codec_source_stage(fm1_project_source_read, &stream, stream.total,
                                  upload, sizeof upload, &ordinary) == FM1_CODEC_FULL);
    assert(fm1_codec_source_fit(fm1_project_source_read, &stream, stream.total,
                                upload, sizeof upload, &packed) == FM1_CODEC_OK);
    assert(packed <= sizeof upload && ordinary > sizeof upload);
    assert(fm1_fixed_runtime_import(&runtime, 1, "IMPORT", upload, packed) == PFS_OK);
    assert(fm1_fixed_bridge_load(&runtime.bridge, 1) == PFS_OK && selected_slot == 1);
    assert(fm1_fixed_bridge_recover(&runtime.bridge) == PFS_OK && selected_slot == 1);

    /* Explicit replacement also preflights the payload before reclaiming. */
    pair_flash[4 * PS_SECTOR + 31] = 0x42;
    assert(fm1_fixed_bridge_save(&runtime.bridge, 2, "RETRY") == PFS_OK);
    assert(fm1_fixed_runtime_export(&runtime, 2, saved, sizeof saved, &length, name) == PFS_OK);
    assert(length == packed && !memcmp(saved, upload, packed) && !strcmp(name, "RETRY"));
    assert(fm1_fixed_bridge_recover(&runtime.bridge) == PFS_OK && selected_slot == 2);

    /* A genuinely oversized edit must not trigger a reclaim or working save. */
    for (unsigned p = 0; p < BR_SYNTH_PARTS; ++p)
        for (unsigned j = 0; j < BR_STEPS; ++j) {
            seed = seed * 1664525u + 1013904223u;
            src_work.synth_condition[p][j] = (seed >> 24) % BR_STEP_COND_COUNT;
            src_work.synth_length[p][j] = (seed >> 8) & 0x3ff;
            src_work.synth_micro[p][j] = (int)(seed >> 27) - 16;
        }
    assert(!br_pattern_snapshot_apply(&src_work));
    pair_flash[6 * PS_SECTOR + 31] = 0x42;
    memcpy(pair_before, pair_flash, sizeof pair_flash);
    assert(fm1_fixed_bridge_save(&runtime.bridge, 3, "FULL") == PFS_FULL);
    assert(!runtime.bridge.fault && !realpark.fenced && selected_slot == 2);
    assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
}

int main(void) {
 check_restore_info();
 check_crc_buffer();
 check_crc_alias();
 check_retry();
 static const int cuts[]={0,1,255,256,511,768,1024,1536,2048,3072,4096,8192}; size_t len; char name[PS_NAME_BYTES];
 setup();assert(fm1_codec_source_encode(fm1_project_source_read,&stream,stream.total,upload,sizeof upload,&len)==FM1_CODEC_OK);
 assert(br_capture(&before_import));memcpy(pair_before,pair_flash,sizeof pair_flash);upload[len-1]^=1;
 assert(fm1_fixed_runtime_import(&runtime,1,"IMPORT",upload,len)!=PFS_OK);assert(!memcmp(pair_before,pair_flash,sizeof pair_flash));upload[len-1]^=1;
 assert(fm1_fixed_runtime_import(&runtime,1,"IMPORT",upload,len)==PFS_OK);assert(selected_slot==0);assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));assert(fm1_fixed_runtime_scan(&runtime,1,name)==PFS_OK&&!strcmp(name,"IMPORT"));
 for(unsigned i=0;i<sizeof cuts/sizeof cuts[0];i++) {setup();assert(br_capture(&before_import));memcpy(pair_before,pair_flash,sizeof pair_flash);pair_budget=cuts[i];(void)fm1_fixed_runtime_import(&runtime,1,"IMPORT",upload,len);pair_budget=-1;assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));assert(selected_slot==0);assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));}
 for(unsigned i=0;i<sizeof cuts/sizeof cuts[0];i++) { setup();assert(fm1_fixed_runtime_import(&runtime,1,"IMPORT",upload,len)==PFS_OK);assert(br_capture(&before_import));memcpy(pair_before,pair_flash,sizeof pair_flash);pair_budget=cuts[i];(void)fm1_fixed_runtime_import(&runtime,1,"REPLACE",upload,len);pair_budget=-1;assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));memset(&realpark,0,sizeof realpark);memset(&runtime,0,sizeof runtime);assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);assert(fm1_fixed_runtime_scan(&runtime,1,name)==PFS_OK);assert(!strcmp(name,"IMPORT")||!strcmp(name,"REPLACE")); }
 puts("import: validation, readback, live/other slots preserved, initial and replacement interruption");return 0;
}
