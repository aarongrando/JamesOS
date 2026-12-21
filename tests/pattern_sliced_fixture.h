/* SPDX-License-Identifier: GPL-3.0-only */
/* Real project boundaries over a simulated, qualified NOR. The virtual
 * transfer timings and extra image buffers are deliberately host-only. */
#include "fixtures/save_nor.h"

static chip nor;
static sl_writer writer;

/* Exercise the actual sequencer between grants. This checks coexistence
 * and render status on host, without assuming any target timing. */
static unsigned render_during_save(void) {
    int32_t out[BR_BLOCK*2u]={0};
    assert(br_playing && !realpark.fenced);
    assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK && br_playing);
    ++capture_blocks;
    for (unsigned i=0; i<BR_BLOCK*2u; ++i)
        if (out[i]) return 1;
    return 0;
}

static int sliced_fence(void *ctx) {
    chip *c=ctx;
    return c->held && !c->raw && !c->parked && !c->failures;
}
static int sliced_fault(void *ctx) { return !sliced_fence(ctx); }

/* Replay the actual issued command sequence, cutting before/after the
 * commit word. Read through the existing owner and boot recovery paths.
 * A committed named slot may coexist with the old working copy. */
typedef struct { unsigned op, addr; } save_command;
static unsigned sliced_replay(fm1_fixed_runtime_port *port, const save_command *cmds,
                              unsigned count, const br_session_t *old, unsigned working) {
    const br_session_t next=session;
    unsigned complete[2]={0}, cuts=0;
    memcpy(pair_flash,pair_before,sizeof pair_flash);
    for (unsigned i=0; i<count; ++i) {
        unsigned addr=cmds[i].addr, side=addr/PAIR==PS_SLOTS;
        int header=cmds[i].op==SL_PROGRAM && !(addr%PS_SECTOR);
        if (cmds[i].op==SL_ERASE)
            memset(pair_flash+addr,0xff,PS_SECTOR);
        else
            memcpy(pair_flash+addr,nor.data+addr,header?92:PAGE/2);
        for (unsigned k=0; k<2; ++k) {
            if (k) {
                if (cmds[i].op==SL_ERASE) break;
                memcpy(pair_flash+addr,nor.data+addr,PAGE);
                if (header) complete[side]=1;
            }
            memset(&runtime,0,sizeof runtime);
            memset(&realpark,0,sizeof realpark);
            assert(fm1_fixed_runtime_bind(&runtime,port)==PFS_OK);
            session=complete[0]?next:*old;
            verify_saved(0,901);
            session=complete[1]?next:*old;
            verify_saved(PS_SLOTS,902);
            br_bpm=45;
            assert(fm1_fixed_bridge_recover(&runtime.bridge)==PFS_OK);
            assert(br_capture(&restored) && !memcmp(&restored,&session,sizeof session));
            ++cuts;
        }
    }
    assert(complete[0] && complete[1]==working && !memcmp(nor.data,pair_flash,sizeof pair_flash));
    return cuts;
}

static void check_sliced_project(fm1_fixed_runtime_port port) {
    enum { SUCCESS, CANCEL, MISSING, RENAMED, FOREIGN_WORKING, BAD_PAYLOAD, TIMED, LATE_PARK };
    port.fixed_partition_auto=1;
    port.begin=frozen_begin;
    for (unsigned version=FM1_PROJECT_ENVELOPE_VERSION; version<=FM1_PROJECT_COMPACT_VERSION; ++version)
    for (unsigned scenario=SUCCESS; scenario<=LATE_PARK; ++scenario) {
        init_runtime_fixture();
        assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);
        assert(fm1_fixed_bridge_save(&runtime.bridge,0,scenario==RENAMED?"OTHER":"PATTERN")==PFS_OK);
        assert(fm1_fixed_runtime_set_write_version(&runtime,version)==PFS_OK);
        if (scenario==MISSING) memset(pair_flash,0xff,PAIR);
        if (scenario==FOREIGN_WORKING) memset(pair_flash+PS_SLOTS*PAIR,0xa1,PAIR);
        memcpy(pair_before,pair_flash,sizeof pair_flash);
        const br_session_t old=session;
        br_bpm=107;
        assert(br_capture(&session));
        quiet=0;
        br_playing=1;
        unsigned sounding=0;
        assert(capture_now(4096)==PFS_OK);
        br_bpm=89;
        br_part[0].step[5]=BR_NOTE_STEP(54,92);
        for (unsigned i=0; i<FM1_PROJECT_PATTERN_BLOCKS; ++i) {
            assert(br_frozen_prepare(&snap,adapter_session,adapter_previous));
            sounding+=render_during_save();
        }
        assert(!memcmp(adapter_session,&session,sizeof session));

        /* Independent host scratch models a future loan, never a parked
         * worker's memory. All source pointers refer to frozen copies. */
        memcpy(&adapter_live,adapter_previous,FM1_PROJECT_SESSION);
        memcpy((uint8_t *)&adapter_live+FM1_PROJECT_SESSION,snap.tail,sizeof snap.tail);
        assert(fm1_project_source_init_version(&stream,adapter_session,&adapter.bank,&adapter_live,
            &adapter.song,valid,NULL,&work,version)==FM1_PROJECT_OK);
        size_t length=0;
        assert(fm1_codec_source_fit(fm1_project_source_read,&stream,stream.total,pair_encoded,
                                    sizeof pair_encoded,&length)==FM1_CODEC_OK);
        if (scenario==BAD_PAYLOAD) pair_encoded[length/2]^=0x80;

        memset(&nor,0,sizeof nor);
        memset(&writer,0,sizeof writer);
        nor.status=SL_IDLE;
        nor.target[0]=PS_SECTOR;
        nor.target[1]=PS_SLOTS*PAIR+PS_SECTOR;
        memcpy(nor.data,pair_flash,sizeof pair_flash);
        fm1_fixed_stage stage=pair_stage;
        stage.safe=sliced_fence;
        stage.faulted=sliced_fault;
        stage.guard_ctx=&nor;
        sl_port bus={.ctx=&nor, .op=nor_operation, .now=nor_now,
                     .validate=fm1_pair_project_validate, .validator=&stage, .require_named=1};
        if (scenario>=TIMED) bus.observe=nor_observe;
        memcpy(bus.role,port.role,sizeof bus.role);
        assert(sl_begin(&writer,&bus,&bounds,TOKEN,0,frozen_slot_name,pair_encoded,length)==SL_PENDING);
        memset(pair_encoded,0x6e,sizeof pair_encoded);
        save_command cmds[32];
        unsigned plans=0, retries=0;
        while (writer.result==SL_PENDING || writer.result==SL_PLAN) {
            if (writer.result==SL_PLAN) {
                ++plans;
                sl_plan(&writer);
                if (scenario==CANCEL && plans==2) assert(sl_cancel(&writer));
                continue;
            }
            sounding+=render_during_save();
            unsigned before=nor.starts;
            assert(++nor.seq<=500);
            if (scenario>=TIMED) {
                uint32_t edge=UINT32_MAX-50000u+nor.seq*bounds.period;
                unsigned phase=nor.seq%5, grants=nor.grants;
                if (scenario==LATE_PARK && writer.verified==1) nor.park_delay=12;
                nor_poll_at(&nor,edge,4000,phase);
                assert(sl_step(&writer,(sl_window){0})==SL_DENIED);
                sl_poll(&writer);
                if (nor.grants==grants) {
                    assert(writer.result==SL_PENDING);
                    ++retries;
                    nor_poll_at(&nor,edge,4000+(5-phase)*100,0);
                    sl_poll(&writer);
                }
                assert(nor.grants==grants+1);
                if (writer.result==SL_HELD) {
                    assert(scenario==LATE_PARK && writer.verified==1);
                    break;
                }
            } else {
                nor.now+=bounds.period;
                sl_window edge={nor.seq,nor.now-3900,nor.now+700,0};
                sl_step(&writer,edge);
            }
            if (nor.starts!=before) {
                assert(nor.starts==before+1 && before<sizeof cmds/sizeof *cmds);
                cmds[before]=(save_command){nor.opcode,nor.addr};
                assert(!sl_cancel(&writer));
            }
            assert(!nor.raw && !nor.parked && !realpark.fenced && br_bpm==89);
        }
        assert(!memcmp(pair_flash,pair_before,sizeof pair_flash));
        br_playing=0;
        quiet=1;
        if (scenario==LATE_PARK) {
            assert(nor.held && nor.parked && !nor.raw && !sl_restart_allowed(&writer));
            assert(writer.gate.stage==SW_FAULT && nor.commits==1 && !sl_cancel(&writer));
            assert(sl_poll(&writer)==SL_DENIED);
            assert(!memcmp(nor.data+PS_SLOTS*PAIR,pair_before+PS_SLOTS*PAIR,PAIR));
            unsigned cuts=sliced_replay(&port,cmds,nor.starts,&old,0);
            printf("Late park v%u: named committed, working preserved, %u boot cuts\n",version,cuts);
            memset(&snap,0,sizeof snap);
            continue;
        }
        assert(sl_restart_allowed(&writer) && !nor.held);
        if (scenario!=SUCCESS && scenario!=TIMED) {
            assert(writer.result==(scenario==CANCEL?SL_CANCELLED:SL_DENIED));
            assert(!nor.starts && !memcmp(nor.data,pair_before,sizeof pair_before));
            memset(&snap,0,sizeof snap);
            continue;
        }
        assert(sounding);
        assert(writer.result==SL_SAVED && writer.verified==3 && nor.commits==2);
        assert(nor.pause_count && nor.resume_count==nor.pause_count);
        /* Byte-for-byte agreement with the ordinary stopped path. */
        assert(commit_snapshot(&port)==PFS_OK && br_bpm==89);
        assert(!memcmp(nor.data,pair_flash,sizeof pair_flash));
        unsigned cuts=sliced_replay(&port,cmds,nor.starts,&old,1);
        if (scenario==TIMED) {
            assert(retries && nor.seq==nor.grants && writer.gate.stage==SW_WAIT);
            printf("Deadline v%u: %u halves, %u later polls, %u boot cuts\n",version,nor.seq,retries,cuts);
        }
        printf("Sliced frozen v%u: %zu bytes, %u grants, %u resumes, %u sounding blocks, %u boot cuts, both copies match\n",
               version,length,nor.grants,nor.resume_count,sounding,cuts);
    }
}
