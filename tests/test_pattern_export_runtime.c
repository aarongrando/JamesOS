#define FM1_CUT_FIXTURE 1
#include "test_pattern_fixed_runtime.c"
#include "pattern_codec_source.h"
#include "pattern_sha256.h"
#include "pattern_crc.h"
static uint8_t upload[PPS_MAX_PAYLOAD];
static br_session_t before_import;
static fm1_fixed_runtime_port port;
static int import_may_erase(void *ctx,uint32_t off) {(void)ctx;return pps_owner_may_erase(&runtime.owner[0],off)||pps_owner_may_erase(&runtime.owner[1],off);}
static void setup(void) {
 memset(&port,0,sizeof port); port.begin=port_begin;port.set_mode=port_mode;port.end=port_end;port.fence=port_fence;port.faulted=port_faulted;port.pair_state=port_state;port.certificate=port_cert;port.activate=port_activate;port.commit_slot=port_slot;port.role[0]=1;port.role[1]=2;port.role[2]=3;port.role[3]=4;port.named_slots=12;port.fixed_partition_auto=1;mutable_port=&port;
 memset(&realpark,0,sizeof realpark);init_runtime_fixture();parkops.may_erase=import_may_erase;assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);assert(fm1_fixed_bridge_save(&runtime.bridge,0,"OLD")==PFS_OK);
}
/* Inject a changed payload on the last transfer to the client. The
 * previous sector CRC and the final header read remain untouched. */
static uint8_t *damage_output;
static unsigned export_reads, damage_read;
static int export_read(void *ctx, uint32_t addr, void *dst, uint32_t n) {
    int rc = raw_read(ctx, addr, dst, n);
    export_reads++;
    if (!rc && n && export_reads == damage_read)
        ((uint8_t *)dst)[0] ^= 1;
    if (!rc && n && dst == damage_output) {
        damage_output[0] ^= 1;
        damage_output = NULL;
    }
    return rc;
}
static void checked_download(void) {
    uint8_t bytes[PPS_MAX_PAYLOAD];
    uint32_t size = 0;
    char name[PS_NAME_BYTES];
    unsigned scan_reads, writes = raw_writes, erases = raw_erases;
    parkops.read_raw = export_read;
    assert(fm1_fixed_runtime_scan(&runtime, 0, name) == PFS_OK);
    scan_reads = export_reads;
    export_reads = 0;
    assert(fm1_fixed_runtime_export(&runtime, 0, bytes, sizeof bytes, &size, name) == PFS_OK);
    assert(export_reads == scan_reads + (size + 255u) / 256u + 1u);
    damage_read = export_reads;
    export_reads = 0;
    size = 0;
    memset(name, 0x5a, sizeof name);
    assert(fm1_fixed_runtime_export(&runtime, 0, bytes, sizeof bytes, &size, name) == PFS_IO);
    assert(export_reads == damage_read && !size && name[0] == 0x5a);
    damage_read = 0;
    damage_output = bytes;
    size = 0;
    memset(name, 0x5a, sizeof name);
    assert(fm1_fixed_runtime_export(&runtime, 0, bytes, sizeof bytes, &size, name) == PFS_IO);
    assert(!damage_output && !size && name[0] == 0x5a);
    assert(!runtime.active && !runtime.bridge.busy && !runtime.bridge.fault && !realpark.fenced);
    /* A torn sibling does not prevent retrieval of the surviving copy. */
    assert(pair_flash[PS_SECTOR + 100] == 0xff);
    pair_flash[PS_SECTOR + 100] = 0x42;
    assert(fm1_fixed_runtime_export(&runtime, 0, bytes, sizeof bytes, &size, name) == PFS_OK);
    assert(size && !strcmp(name, "OLD") && pair_flash[PS_SECTOR + 100] == 0x42);
    pair_flash[PS_SECTOR + 100] = 0xff;
    assert(writes == raw_writes && erases == raw_erases);
    parkops.read_raw = raw_read;
}
/* Real session capture, codec conversion and simulated named/working pairs. */
static size_t encoded_size(unsigned version, uint8_t *out) {
    size_t needed;
    assert(fm1_project_source_init_version(&stream, session.b, &source, &src_live, &src_song,
                                           valid, NULL, &work, version) == FM1_PROJECT_OK);
    int rc = fm1_codec_source_encode(fm1_project_source_read, &stream, stream.total,
                                     out, PPS_MAX_PAYLOAD, &needed);
    assert(rc == (needed > PPS_MAX_PAYLOAD ? FM1_CODEC_FULL : FM1_CODEC_OK));
    return needed;
}
static void check_compact(void) {
    static uint8_t small[PPS_MAX_PAYLOAD], regular[PPS_MAX_PAYLOAD];
    char slotname[PS_NAME_BYTES];
    uint32_t n;
    size_t n7, n8;
    setup();
    assert(runtime.adapter->source.header[4] == 7);
    assert(br_capture(&session) && !br_pattern_snapshot_capture(&src_live));
    n7 = encoded_size(7, regular);
    assert(fm1_fixed_runtime_export(&runtime, 0, upload, sizeof upload, &n, slotname) == PFS_OK);
    assert(n == n7 && !memcmp(upload, regular, n));
    uint32_t full = stream.total;
    n8 = encoded_size(8, small);
    assert(stream.total + 3008u == full && stream.header[4] == 8 && n8 < n7);
    /* Re-seal the outer checksum so malformed fields reach their validators. */
    uint32_t bad[] = {4, 18, 19, 20, 22, 24 + 572, 24 + 576, stream.offset[source.active] + 13};
    memset(restored.b, 0xa7, sizeof restored);
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        assert(!fm1_project_source_read(&stream, 0, wire, stream.total));
        wire[bad[i]] ^= 0xff;
        memset(wire + 12, 0, 4);
        uint32_t crc = ~fm1_crc_extend(~0u, wire, stream.total);
        memcpy(wire + 12, &crc, 4);
        assert(fm1_project_decode(wire, stream.total, valid, NULL, &work, restored.b, &dest,
                                  dest_arena, sizeof dest_arena, &dst_live, &dst_song) ==
               FM1_PROJECT_INVALID);
    }
    assert(!fm1_project_source_read(&stream, 0, wire, stream.total));
    assert(fm1_project_decode(wire, stream.total - 1, valid, NULL, &work, restored.b, &dest,
                              dest_arena, sizeof dest_arena, &dst_live, &dst_song) ==
           FM1_PROJECT_INVALID);
    for (unsigned i = 0; i < sizeof restored; ++i) assert(restored.b[i] == 0xa7);
    assert(fm1_project_decode(wire, stream.total, valid, NULL, &work, restored.b, &dest, dest_arena,
                              sizeof dest_arena, &dst_live, &dst_song) == FM1_PROJECT_OK);
    assert(work.decoded_version == 8 && !memcmp(restored.b, session.b, sizeof restored));
    assert(!memcmp(&src_live, &dst_live, sizeof src_live));
    assert(fm1_compressed_project_decode(small, n8, valid, NULL, &work, restored.b, &dest, dest_arena,
                                         sizeof dest_arena, &dst_live, &dst_song) == FM1_PROJECT_OK);
    assert(work.decoded_version == 8 && !memcmp(restored.b, session.b, sizeof restored));
    /* v8 -> v7 yields the complete original, including all inactive patterns and the song. */
    assert(fm1_project_source_init(&stream, restored.b, &dest, &dst_live, &dst_song, valid, NULL,
                                   &work) == FM1_PROJECT_OK);
    size_t back;
    assert(fm1_codec_source_encode(fm1_project_source_read, &stream, stream.total,
                                   upload, sizeof upload, &back) == FM1_CODEC_OK);
    assert(back == n7 && !memcmp(upload, regular, n7));
    printf("compact example: v7 %zu, v8 %zu, exact v7 backup\n", n7, n8);
    src_live.kit_retrig[63][3] ^= 1;
    assert(fm1_project_source_init_version(&stream, session.b, &source, &src_live, &src_song,
                                           valid, NULL, &work, 8) == FM1_PROJECT_INVALID);
    src_live.kit_retrig[63][3] ^= 1;
    memcpy(pair_before, pair_flash, sizeof pair_flash);
    assert(fm1_fixed_runtime_import(&runtime, 2, "COMPACT", small, n8) == PFS_INVALID);
    assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
    assert(fm1_fixed_runtime_set_write_version(&runtime, 9) == PFS_INVALID);
    assert(fm1_fixed_runtime_set_write_version(&runtime, 8) == PFS_OK);
    assert(fm1_fixed_runtime_import(&runtime, 2, "COMPACT", small, n8) == PFS_OK);
    assert(fm1_fixed_runtime_export(&runtime, 2, upload, sizeof upload, &n, slotname) == PFS_OK);
    assert(n == n8 && !memcmp(upload, small, n));
    /* Find the first dense example that only fits in v8. The legacy export
     * must report its full size without modifying an undersized backup. */
    uint32_t seed = 49061u;
    for (unsigned i = 0; i < 192u; i++) {
        unsigned p = i / 64u, j = i % 64u;
        seed = seed * 1664525u + 1013904223u;
        src_live.step[p][j] = BR_NOTE_STEP(seed >> 21, seed >> 9) | (seed & BR_STEP_TIE);
        src_live.synth_micro[p][j] = (int8_t)((int)(seed >> 27) - 16);
        src_live.synth_length[p][j] = seed & 1023u;
        src_live.synth_note[p][j] = (seed >> 8) & 127u;
        src_live.synth_condition[p][j] = seed % BR_STEP_COND_COUNT;
        if (i % 16u != 15u) continue;
        assert(!br_pattern_snapshot_apply(&src_live) && br_capture(&session));
        memset(regular, 0xa7, sizeof regular);
        n7 = encoded_size(7, regular);
        if (n7 > PPS_MAX_PAYLOAD) break;
    }
    assert(n7 > PPS_MAX_PAYLOAD);
    for (unsigned i = 0; i < sizeof regular; ++i) assert(regular[i] == 0xa7);
    n8 = encoded_size(8, small);
    assert(n8 <= PPS_MAX_PAYLOAD);
    printf("compact dense: v7 %zu, v8 %zu, limit %u\n", n7, n8, PPS_MAX_PAYLOAD);
    assert(fm1_fixed_runtime_set_write_version(&runtime, 7) == PFS_OK);
    memcpy(pair_before, pair_flash, sizeof pair_flash);
    assert(fm1_fixed_bridge_save(&runtime.bridge, 3, "DENSE") == PFS_FULL);
    assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
    assert(fm1_fixed_runtime_set_write_version(&runtime, 8) == PFS_OK);
    assert(fm1_fixed_bridge_save(&runtime.bridge, 3, "DENSE") == PFS_OK);
    assert(fm1_fixed_runtime_export(&runtime, 3, upload, sizeof upload, &n, slotname) == PFS_OK);
    assert(n == n8 && !memcmp(upload, small, n8));
    br_bpm = 64;
    assert(fm1_fixed_bridge_load(&runtime.bridge, 3) == PFS_OK);
    assert(br_capture(&restored) && !memcmp(restored.b, session.b, sizeof session));
    assert(!br_pattern_snapshot_capture(&dst_live) && !memcmp(&dst_live, &src_live, sizeof src_live));
    /* Even with compact writes disabled, the reader can recover the working copy. */
    assert(fm1_fixed_runtime_set_write_version(&runtime, 7) == PFS_OK);
    br_bpm = 75;
    memcpy(pair_before, pair_flash, sizeof pair_flash);
    assert(fm1_fixed_bridge_recover(&runtime.bridge) == PFS_OK);
    assert(br_capture(&restored) && !memcmp(restored.b, session.b, sizeof session));
    assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
    /* Overflow in both formats must leave the previous named and working copies intact. */
    for (unsigned i = 0; i < 64; i++) {
        for (unsigned lane = 0; lane < 4; lane++) {
            seed = seed * 1664525u + 1013904223u;
            src_live.kit_length[i][lane] = seed & 1023u;
            src_live.kit_velocity[i][lane] = (seed >> 10) & 127u;
            src_live.kit_micro[i][lane] = (int8_t)((int)(seed >> 27) - 16);
            src_live.kit_pitch[i][lane] = 36 + (seed >> 17) % 49;
            src_live.kit_condition[i][lane] = seed % BR_STEP_COND_COUNT;
        }
    }
    assert(!br_pattern_snapshot_apply(&src_live) && br_capture(&session));
    n8 = encoded_size(8, small);
    assert(n8 > PPS_MAX_PAYLOAD);
    assert(fm1_fixed_runtime_set_write_version(&runtime, 8) == PFS_OK);
    assert(fm1_fixed_bridge_save(&runtime.bridge, 3, "TOO FULL") == PFS_FULL);
    assert(!memcmp(pair_before, pair_flash, sizeof pair_flash));
    printf("compact overflow: %zu, named and working copies unchanged\n", n8);
}
int main(void) {
 uint32_t length=0; char name[PS_NAME_BYTES]; uint8_t snapshot[PPS_MAX_PAYLOAD];
 setup(); assert(br_capture(&before_import)); memcpy(pair_before,pair_flash,sizeof pair_flash);
 checked_download();
 assert(fm1_fixed_runtime_export(&runtime,0,snapshot,sizeof snapshot,&length,name)==PFS_OK);
 assert(length && length<=PPS_MAX_PAYLOAD && !strcmp(name,"OLD"));
 assert(!memcmp(pair_before,pair_flash,sizeof pair_flash)); assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));
 assert(fm1_fixed_runtime_export(&runtime,12,snapshot,sizeof snapshot,&length,name)==PFS_INVALID);
 assert(fm1_fixed_runtime_export(&runtime,1,snapshot,sizeof snapshot,&length,name)==PFS_EMPTY);
 assert(fm1_fixed_runtime_export(&runtime,0,snapshot,1,&length,name)==PFS_INVALID);
 assert(fm1_fixed_runtime_import(&runtime,1,"COPY",snapshot,length)==PFS_OK);
 { uint8_t copy[PPS_MAX_PAYLOAD];uint32_t n;char nm[PS_NAME_BYTES];assert(fm1_fixed_runtime_export(&runtime,1,copy,sizeof copy,&n,nm)==PFS_OK);assert(n==length&&!memcmp(copy,snapshot,n)&&!strcmp(nm,"COPY")); }

 { fm1_pattern_sha256 sha;uint8_t hash[32],wrong[32];unsigned erased;
   assert(!fm1_pattern_sha256_init(&sha)&&!fm1_pattern_sha256_update(&sha,snapshot,length)&&!fm1_pattern_sha256_final(&sha,hash));
   memcpy(wrong,hash,32);wrong[0]^=1;memcpy(pair_before,pair_flash,sizeof pair_flash);erased=raw_erases;
   assert(fm1_fixed_runtime_delete_experiment(&runtime,1,"COPY",wrong,0)==PFS_INVALID);
   assert(raw_erases==erased&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
   assert(fm1_fixed_runtime_delete_experiment(&runtime,1,"COPY",hash,0)==PFS_OK);
   assert(fm1_fixed_runtime_export(&runtime,1,snapshot,sizeof snapshot,&length,name)==PFS_EMPTY);
   assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));
   assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));
   assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));
   /* Model the damaged older half of this slot after an interrupted erase. */
   assert(fm1_fixed_runtime_import(&runtime,1,"COPY",snapshot,length)==PFS_OK);
   pair_flash[3u*PS_SECTOR+100u]=0x42;memcpy(pair_before,pair_flash,sizeof pair_flash);erased=raw_erases;
   assert(fm1_fixed_runtime_delete_experiment(&runtime,1,"COPY",hash,0)==PFS_INVALID);
   assert(raw_erases==erased&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
   assert(fm1_fixed_runtime_delete_experiment(&runtime,1,"COPY",wrong,1)==PFS_INVALID);
   assert(raw_erases==erased&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
   assert(fm1_fixed_runtime_delete_experiment(&runtime,1,"COPY",hash,1)==PFS_OK);
   assert(fm1_fixed_runtime_export(&runtime,1,snapshot,sizeof snapshot,&length,name)==PFS_EMPTY);
   assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));
   assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));
   assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));
   /* The separate unavailable-slot flow fingerprints both sectors and will
    * never erase a readable project or an altered pair. */
   assert(fm1_fixed_runtime_import(&runtime,1,"COPY",snapshot,length)==PFS_OK);
   {uint8_t raw_digest[32],bad_raw[32];
    assert(fm1_fixed_runtime_inspect_unreadable_experiment(&runtime,1,raw_digest)==PFS_INVALID);
    pair_flash[2u*PS_SECTOR]|=1u;memcpy(pair_before,pair_flash,sizeof pair_flash);erased=raw_erases;
    assert(fm1_fixed_runtime_inspect_unreadable_experiment(&runtime,1,raw_digest)==PFS_OK);
    assert(raw_erases==erased&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
    memcpy(bad_raw,raw_digest,32);bad_raw[0]^=1;
    assert(fm1_fixed_runtime_clear_unreadable_experiment(&runtime,1,bad_raw)==PFS_INVALID);
    assert(raw_erases==erased&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
    assert(fm1_fixed_runtime_clear_unreadable_experiment(&runtime,1,raw_digest)==PFS_OK);
    assert(fm1_fixed_runtime_export(&runtime,1,snapshot,sizeof snapshot,&length,name)==PFS_EMPTY);
    assert(!memcmp(pair_before,pair_flash,2u*PS_SECTOR));
    assert(!memcmp(pair_before+4u*PS_SECTOR,pair_flash+4u*PS_SECTOR,sizeof pair_flash-4u*PS_SECTOR));
    assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));
   }
 }
 check_compact();
 puts("export: validated snapshot, empty and invalid slots, live state and flash preserved");return 0;
}
