/* Hardware-specific backend for the shared SAVE interface. */
#if (defined(FM1_DEVICE) && FM1_DEVICE) || defined(FM1_START_NOTE_TEST)
#include "start_note.h"
#define FM1_NOTE_VERIFIED_SAVE() fm1_start_note_saved(&fm1_start_note)
#else
#define FM1_NOTE_VERIFIED_SAVE() ((void)0)
#endif
#if   defined(FM1_PATTERN_PROJECT_TARGET) && FM1_PATTERN_PROJECT_TARGET
#if !defined(FM1_PATTERN_TARGET) || !FM1_PATTERN_TARGET
#error "Target project UI requires the target pattern experiment"
#endif
#define BR_PATTERN_PROJECT_UI 1
#define BR_PATTERN_PROJECT_UI_TARGET 1
#include "pattern_project_adapter.h"
#if defined(FM1_DEVICE) || defined(BR_SAVE_FAST_LIST_TEST)
#include "pattern_fixed_runtime.h"
extern int br_pp_target_preview(unsigned, fm1_project_list_entry *);
#endif
extern int br_pp_target_scan(unsigned, char [13]);
extern int br_pp_target_save(unsigned, const char *);
extern int br_pp_target_load(unsigned);
extern int br_pp_target_init_project(void);
extern int br_pp_target_recover(int *);
extern int br_pp_target_ready(void);
#define br_pp_ui_scan br_pp_target_scan
#define br_pp_ui_save br_pp_target_save
#define br_pp_ui_load br_pp_target_load
#define br_pp_ui_init_project br_pp_target_init_project
#define br_pp_ui_recover br_pp_target_recover
#else
#define BR_PATTERN_PROJECT_UI 0
#define BR_PATTERN_PROJECT_UI_TARGET 0
#endif
#define ES_SLOTS 12
typedef struct { char name[PS_NAME_BYTES]; } es_record;
static struct {
    int mode, action, slot, slot_purpose, current, pending, target, choice, cursor, name_from, rec_pending, rec_used;
    char name[13], error[32], notice[32];
    br_session_t factory;
} es
#if defined(__ELF__) && !defined(DINGHY_HOST)
__attribute__((section(".pool"), aligned(4)))
#endif
;
/* 0 unknown, 1 valid, 2 empty, 3 foreign/corrupt, 4 read error. 5-7 are
 * provisional fast-list results; actions still require the full slot scan. `old`: a state-3
 * slot holds a project in an older save format (shown OLD FORMAT, never loaded,
 * replaceable by SAVE after the usual confirm). */
static struct { uint8_t state, old; char name[PS_NAME_BYTES]; } es_directory[ES_SLOTS];
#if BR_PATTERN_PROJECT_UI_TARGET
static uint32_t es_project_fault;
/* 0: waiting for startup recovery, 1: ready, 2: recovery failed. */
static uint32_t es_project_boot_state;
#endif
static int es_slot_ready(int slot) { return slot>=0 && slot<ES_SLOTS && es_directory[slot].state>=1 && es_directory[slot].state<=3; }
static int es_slot_loadable(int slot) { return es_slot_ready(slot) && es_directory[slot].state==1; }
static int es_slot_retry(int slot) {
#if BR_PATTERN_PROJECT_UI_TARGET
    if(es_project_fault)return 0;
#endif
    if(slot<0 || slot>=ES_SLOTS || es_directory[slot].state!=4)return 0;
    es_directory[slot].state=0;return 1;
}
static int es_latest(int slot, es_record *out, int *copy) {
    const char *name; unsigned state;
    if(slot<0 || slot>=ES_SLOTS) return 0;
    state=es_directory[slot].state;
    if(state==2 || state==6) return 0;
    /* A live transport pauses the directory walk. Keep cached rows usable. */
    const char *pending=br_playing?"STOP TO SCAN":"SCANNING";
#if BR_PATTERN_PROJECT_UI_TARGET
    name=(state==1 || state==5)?es_directory[slot].name:state==3?(es_directory[slot].old?"OLD FORMAT":"USED DATA"):state==7?"USED DATA":state==4?"READ ERROR":!br_pp_target_ready() || es_project_boot_state!=1u?"LOCKED":pending;
#else
    name=state==1?es_directory[slot].name:state==3?(es_directory[slot].old?"OLD FORMAT":"USED DATA"):state==4?"READ ERROR":pending;
#endif
    if(out)br_text_copy(out->name,name,sizeof out->name);
    if(copy)*copy=0;
    return 1;
}
static void es_error(const char *s) { es.notice[0]=0;br_text_copy(es.error,s,sizeof es.error);br_message(s);br_ui.message_until+=2000u; }
/* Caller holds the quiescent transaction. */
#if BR_PATTERN_PROJECT_UI
static void es_scan_slot(int slot) {
    char name[13]; int rc;
    fm1_project_old_format_seen=0u;
    rc=br_pp_ui_scan((unsigned)slot,name);
#if BR_PATTERN_PROJECT_UI_TARGET
    if(rc==FM1_PROJECT_ROLLBACK_FAILED){es_project_fault=1u;es_directory[slot].state=4;es_error("RECOVERY NEEDED");return;}
#endif
    es_directory[slot].state=(uint8_t)(rc==PFS_OK?1:rc==PFS_EMPTY?2:rc==PFS_INVALID?3:4);
    es_directory[slot].old=(uint8_t)(rc==PFS_INVALID && fm1_project_old_format_seen);
    if(rc==PFS_OK)br_text_copy(es_directory[slot].name,name,sizeof es_directory[slot].name);
    br_ui.redraw=1;
}
#else
static void es_scan_slot(int slot) {
    int rc; ps_info info;
    rc=ps_load(&br_project_store,(uint32_t)slot,&br_loaded,&info);
    es_directory[slot].state=(uint8_t)(rc==PS_OK?1:rc==PS_EMPTY?2:rc==PS_CORRUPT?3:4);
    if(rc==PS_OK)br_text_copy(es_directory[slot].name,info.name,sizeof es_directory[slot].name);
    br_ui.redraw=1;
}
#endif
#if BR_PATTERN_PROJECT_UI
/* The host configures the owner and store after br_app_init, then calls this
 * once to restore the last committed working project. */
static void br_project_host_ui_reset(void) {
    br_saved_sound_take();   /* a project was loaded, made or recovered: its sounds are what OCT- + SAVE puts back */
}
#if BR_PATTERN_PROJECT_UI_TARGET
/* The target bridge calls this only inside its owned project transaction. */
static int br_project_target_factory(void *context,uint8_t *out,size_t length) {
    (void)context;
    if(!out || length!=sizeof es.factory || !br_diagnostic_restore_in_progress || br_playing) return 0;
    memcpy(out,&es.factory,sizeof es.factory); return 1;
}
static int br_project_target_recover(void) {
    int slot=-1, rc;
    if(br_playing) return PFS_INVALID;
    fm1_project_old_format_seen=0u;
    rc=br_pp_ui_recover(&slot);
    if(rc==FM1_PROJECT_ROLLBACK_FAILED){es_project_fault=1u;es_error("RECOVERY NEEDED");}
    if(rc==PFS_OK || rc==FM1_PROJECT_SAFE_EMPTY || rc==FM1_PROJECT_FOREIGN_WORKING) es_project_boot_state=1u;
    /* The working project is in an older save format: start from defaults, the
     * store stays usable and the next SAVE replaces it. */
    if(rc==FM1_PROJECT_FOREIGN_WORKING && fm1_project_old_format_seen) br_message("OLD PROJECT NOT LOADED");
    if(rc==PFS_OK) { br_project_host_ui_reset(); es.current=slot; if(slot>=0 && slot<ES_SLOTS) es_scan_slot(slot); }
    return rc;
}
#else
static int br_project_host_recover(void) {
    int slot=-1, rc;
    if(br_playing || !br_quiescent_transaction_begin()) return PFS_INVALID;
    rc=br_pp_ui_recover(&slot);
    if(rc==PFS_OK) { br_project_host_ui_reset(); es.current=slot; if(slot>=0 && slot<ES_SLOTS) es_scan_slot(slot); }
    br_quiescent_transaction_end();
    return rc;
}
#endif
#endif
static void es_scan_tick(void) {
    int slot;
#if BR_PATTERN_PROJECT_UI_TARGET
    if(es_project_fault || !br_pp_target_ready() || es_project_boot_state!=1u)return;
#endif
    if(!es.mode || br_playing || !br_engine_quiet() || !br_fx_quiet())return;
#if BR_PATTERN_PROJECT_UI_TARGET && defined(FM1_PATTERN_DEVICE) && FM1_PATTERN_DEVICE && defined(FM1_PATTERN_V16_ONLY) && FM1_PATTERN_V16_ONLY
    /* The protected settings record is independent of the pattern partition.
     * Only a legacy migration still owns the project scratch buffers. */
    if(br_pattern_session_scratch_blocked())return;
#else
    if(br_session_save_blocked())return;
#endif
#if BR_PATTERN_PROJECT_UI_TARGET && (defined(FM1_DEVICE) || defined(BR_SAVE_FAST_LIST_TEST))
    /* The action, name and confirmation screens need no directory I/O.
     * Preview one visible row at a time, cursor first. Full checks for
     * the selected project still gate every action in es_confirm(). */
    if(es.mode!=3 || (unsigned)es.slot>=ES_SLOTS)return;
    int first=br_clip(es.slot-2,0,ES_SLOTS-5);
    slot=es.slot;
    if(es_directory[slot].state){
        for(slot=first;slot<first+5;slot++)if(!es_directory[slot].state)break;
    }
    if(slot<first+5) {
        fm1_project_list_entry entry;
        uint32_t recording=br_recording; int rc;
        br_recording=0u; rc=br_pp_target_preview((unsigned)slot,&entry); br_recording=recording;
        if(rc==PFS_OK) {
            es_directory[slot].state=(uint8_t)(entry.state==FM1_LIST_PRESENT?5:entry.state==FM1_LIST_EMPTY?6:7);
            if(entry.state==FM1_LIST_PRESENT) br_text_copy(es_directory[slot].name,entry.name,PS_NAME_BYTES);
            br_ui.redraw=1u;
            return;
        }
        if(rc==FM1_PROJECT_ROLLBACK_FAILED){es_project_fault=1u;es_error("RECOVERY NEEDED");return;}
        /* Retain the full scan fallback on a failed preview. */
    } else {
        /* Resolve OLD FORMAT and torn siblings for a settled selection.
         * Leave other rows provisional until visited. */
        slot=es.slot;
        if(es_directory[slot].state<5)return;
    }
#else
    for(slot=0;slot<ES_SLOTS;slot++) if(!es_directory[slot].state)break;
#endif
#if BR_PATTERN_PROJECT_UI_TARGET
    if(slot==ES_SLOTS)return;
    /* Project storage requires REC disarmed even for its directory scan.
     * Restore the arm state before returning to the normal input loop. */
    { uint32_t recording=br_recording; br_recording=0u;
      es_scan_slot(slot); br_recording=recording; }
#else
    if(slot==ES_SLOTS || !br_quiescent_transaction_begin())return;
    es_scan_slot(slot);br_quiescent_transaction_end();
#endif
}
static int es_silence_for_save(void);
#ifndef ES_STORAGE_FEEDBACK_SYNC
#define ES_STORAGE_FEEDBACK_SYNC() lcd_sync()
#endif
/* Storage can block the foreground for a long time. Paint a compact cue now,
 * including any previously held canvas rows, and wait for the panel DMA to
 * finish before touching the engine or project store. Audio interrupts remain
 * enabled. The next ordinary draw must repair the strip we replaced. */
static void es_storage_feedback(const char *text) {
    cv_begin(240u,24u,BR_BACKGROUND);
    cv_ox=0;cv_oy=0;
    br_widget_text_2x((240-br_widget_text_width_scaled(text,2))/2,4,text,C_WHITE);
    cv_blit(0u,216u);
    ES_STORAGE_FEEDBACK_SYNC();
    br_pass.epoch+=0x9e3779b9u;
    br_ui.redraw=1u;
}
#if BR_PATTERN_PROJECT_UI
static int es_write_result(int rc,int slot,const char *name) {
    if(rc==FM1_PROJECT_WORKING_FAILED){es_directory[slot].state=0;es_error("SAVED; WORK SAVE FAILED");return 0;}
    if(rc==FM1_PROJECT_ROLLBACK_FAILED){
#if BR_PATTERN_PROJECT_UI_TARGET
        es_project_fault=1u;
#endif
        es_error("RECOVERY NEEDED");return 0;
    }
    if(rc!=PFS_OK){es_error(rc==PFS_FULL?"STORE FULL":"SAVE FAILED");return 0;}
    FM1_NOTE_VERIFIED_SAVE(); /* explicit user SAVE succeeded and was read back */
    es_directory[slot].state=1;br_text_copy(es_directory[slot].name,name,sizeof es_directory[slot].name);
    es.current=slot;es.error[0]=0;return 1;
}
static int es_write(int slot,const char *name) {
    int rc;
#if BR_PATTERN_PROJECT_UI_TARGET
    if(es_project_fault){es_error("RECOVERY NEEDED");return 0;}
    if(!br_pp_target_ready() || es_project_boot_state!=1u){es_error(es_project_boot_state==2u?"RECOVERY FAILED":"STORE LOCKED");return 0;}
#endif
    if(!es_slot_ready(slot)){es_error("SCANNING SLOTS");return 0;}
    if(!br_stop_for_storage()){es_error("STOP MIDI CLOCK");return 0;}
    es_storage_feedback("SAVING...");
    if(!es_silence_for_save()){es_error("BUSY");return 0;}
#if !BR_PATTERN_PROJECT_UI_TARGET
    if(!br_quiescent_transaction_begin()){es_error("BUSY");return 0;}
#endif
    /* Storage requires REC disarmed. This is a temporary pause, not a
     * user-facing REC toggle: restore the previous state even on failure. */
    { uint32_t recording=br_recording; br_recording=0u;
      rc=br_pp_ui_save((unsigned)slot,name); br_recording=recording; }
#if !BR_PATTERN_PROJECT_UI_TARGET
    br_quiescent_transaction_end();
#endif
    if(rc==PFS_OK || rc==FM1_PROJECT_WORKING_FAILED) br_saved_sound_take();   /* the slot holds the live sounds */
    return es_write_result(rc,slot,name);
}
#else
static int es_write(int slot,const char *name) {
    int rc; ps_info info;
    if(!es_slot_ready(slot)){es_error("SCANNING SLOTS");return 0;}
    if(!br_stop_for_storage()){es_error("STOP MIDI CLOCK");return 0;}
    es_storage_feedback("SAVING...");
    if(!es_silence_for_save()){es_error("BUSY");return 0;}
    { uint32_t recording=br_recording; br_recording=0u;
      rc=br_project_save((uint32_t)slot,name,es_directory[slot].state==3,&info); br_recording=recording; }
    if(rc!=PS_OK){es_error("SAVE FAILED");es_directory[slot].state=0;return 0;}
    br_saved_sound_take();
    FM1_NOTE_VERIFIED_SAVE(); /* explicit user SAVE succeeded and was read back */
    es_directory[slot].state=1;br_text_copy(es_directory[slot].name,info.name,sizeof es_directory[slot].name);
    es.current=slot;es.error[0]=0;return 1;
}
#endif
static void es_close(void) { es.mode=0;es.pending=0;es.error[0]=0;es.notice[0]=0;br_draw_layout_old=0xffffffffu;br_ui.redraw=1; }
#if BR_PATTERN_PROJECT_UI
static void es_finish_pending(void) {
    int rc;
#if BR_PATTERN_PROJECT_UI_TARGET
    if(es_project_fault){es_error("RECOVERY NEEDED");return;}
    if(!br_pp_target_ready() || es_project_boot_state!=1u){es_error(es_project_boot_state==2u?"RECOVERY FAILED":"STORE LOCKED");return;}
#endif
    if(!br_stop_for_storage()){es_error("STOP MIDI CLOCK");return;}
    if(es.pending!=2 && !es_silence_for_save()){es_error("BUSY");return;}   /* notes and effect tails are cut, as SAVE does */
    es_storage_feedback(es.pending==1?"LOADING...":"INITIALIZING...");
    if(es.pending==2 && !es_silence_for_save()){es_error("BUSY");return;}
#if !BR_PATTERN_PROJECT_UI_TARGET
    if(!br_quiescent_transaction_begin()){es_error("BUSY");return;}
#endif
    if(es.pending==2) {
        uint32_t recording=br_recording; br_recording=0u;
        rc=br_pp_ui_init_project(); br_recording=recording;
    } else rc=es.pending==1?br_pp_ui_load((unsigned)es.target):PFS_INVALID;
#if !BR_PATTERN_PROJECT_UI_TARGET
    br_quiescent_transaction_end();
#endif
#if BR_PATTERN_PROJECT_UI_TARGET
    if(rc==FM1_PROJECT_NEW_WORKING_ONLY){es_error("WORK SAVED; INIT FAILED");return;}
#endif
    if(rc==FM1_PROJECT_WORKING_FAILED){
        br_project_host_ui_reset(); es.current=es.pending==1?es.target:-1;
        es_error(es.pending==1?"LOADED; WORK SAVE FAILED":"INIT; WORK SAVE FAILED"); return;
    }
    if(rc==FM1_PROJECT_ROLLBACK_FAILED){
#if BR_PATTERN_PROJECT_UI_TARGET
        es_project_fault=1u;
#endif
        es_error("RECOVERY NEEDED");return;
    }
    if(rc!=PFS_OK){
#if BR_PATTERN_PROJECT_UI_TARGET
        es_error(rc==PFS_FULL?"STORE FULL":es.pending==1?"LOAD FAILED":"INIT FAILED");
#else
        es_error(rc==PFS_FULL?"STORE FULL":es.pending==1?"LOAD FAILED":"INIT FAILED");
#endif
        return;
    }
    br_project_host_ui_reset(); es.current=es.pending==1?es.target:-1;es_close();
}
#else
static void es_finish_pending(void) {
    int rc;
    if(!br_stop_for_storage()){es_error("STOP MIDI CLOCK");return;}
    if(es.pending!=2 && !es_silence_for_save()){es_error("BUSY");return;}   /* notes and effect tails are cut, as SAVE does */
    es_storage_feedback(es.pending==1?"LOADING...":"INITIALIZING...");
    if(es.pending==2 && !es_silence_for_save()){es_error("BUSY");return;}
    if(es.pending==2) {
        uint32_t recording=br_recording; br_recording=0u;
        rc=br_project_init(&es.factory); br_recording=recording;
    } else rc=es.pending==1?br_project_load((uint32_t)es.target,0):PS_INVALID;
    if(rc!=PS_OK){es_error(es.pending==1?"LOAD FAILED":"INIT FAILED");return;}
    br_saved_sound_take();
    es.current=es.pending==1?es.target:-1;es_close();
}
#endif
static void es_name_begin(void) {
    int i;memset(es.name,0,sizeof es.name);es.name_from=es.mode;
    if(es_slot_loadable(es.slot))br_text_copy(es.name,es_directory[es.slot].name,sizeof es.name);
    else {br_text_copy(es.name,"SLOT 00",sizeof es.name);es.name[5]=(char)('0'+(es.slot+1)/10);es.name[6]=(char)('0'+(es.slot+1)%10);}
    for(i=0;i<12 && es.name[i];i++){}
    for(;i<12;i++)es.name[i]=' ';
    es.name[12]=0;es.cursor=0;es.mode=4;es.error[0]=0;
}
/* A stopped SAVE should silence active notes and effect tails immediately.
 * Reinitialize only under the existing audio-quiescent transaction, as in
 * the validated session restore path. Playback is never stopped implicitly. */
static int es_silence_for_save(void) {
    uint32_t i;
    if (br_playing) return 0;
    if (br_engine_quiet() && br_fx_quiet()) {
        /* A channel change or load may already have silenced a lost note.
         * Clear its retired route too, so the next strike releases immediately.
         * Keep any live owners and the paused sequencer's position intact. */
        uint32_t irq;
        if (!br_foreground_mutation_begin(&irq)) return 0;
        for (i=0u;i<BR_MIDI_ROUTE_NOTES;++i)
            if (!br_midi_routes.note[i].targets) br_midi_routes.note[i].channel=0u;
        br_foreground_mutation_end(irq);
        return 1;
    }
    if (!br_quiescent_transaction_begin()) return 0;
    for (i=0u;i<7u;++i) br_midi_output_release_destination(i);
    /* Every note ends here, so no note-off is owed: forget them all. A silence is the remedy for a note whose
     * note-off was lost (a pulled cable, a sender switched off with a key down); a kept entry would take the
     * next strike's note-off for the lost one, and that strike would hang. A key still held through the
     * silence lets go later: its note-off finds no entry and does nothing. */
    br_midi_route_forget_all(&br_midi_routes);
    br_record_note_cancel_all();
    memset(br_ui.held_note,0,sizeof br_ui.held_note);
    memset(br_ui.held_arp,0,sizeof br_ui.held_arp);
    memset(br_ui.sustain_note,0,sizeof br_ui.sustain_note);
    memset(br_ui.sustain_gen,0,sizeof br_ui.sustain_gen);
    memset(br_arp_keys,0,sizeof br_arp_keys);
    br_engine_init();br_fx_init();
    if (br_engine_quiet() && br_fx_quiet()) br_fx_warm_controls_quiescent();
    i = br_engine_quiet() && br_fx_quiet();
    br_quiescent_transaction_end();
    return (int)i;
}
/* A slot the menu has not read yet (it reads only while nothing plays or rings): stop, silence and read it now. */
static void es_scan_now(int slot) {
    if(es_slot_ready(slot) || !br_stop_for_storage() || !es_silence_for_save())return;
#if BR_PATTERN_PROJECT_UI_TARGET
    if(!es_project_fault && br_pp_target_ready() && es_project_boot_state==1u){
        uint32_t recording=br_recording; br_recording=0u; es_scan_slot(slot); br_recording=recording;
    }
#else
    if(br_quiescent_transaction_begin()){ es_scan_slot(slot); br_quiescent_transaction_end(); }
#endif
}
static void es_open(void) {
    uint32_t k;
    for(k=0;k<27;k++)if(br_ui.held_note[k])BR_FOREGROUND_MUTATE(br_key_up(k));
    if(br_step_press_pending() || br_ui.step_edit_active)BR_FOREGROUND_MUTATE(br_step_edit_end());
    if (!br_playing) (void)es_silence_for_save();
    es.mode=1;es.action=0;es.slot=es.current>=0?es.current:0;es.slot_purpose=0;es.pending=0;es.error[0]=0;es.notice[0]=0;br_ui.redraw=1;
}
#if BR_FROZEN_SAVE
/* The storage bridge freezes the live project now and owns the bytes through
 * cancellation or a successful verified commit. No transport stop, silence
 * or flash operation is requested here while playback continues. */
extern int br_pp_target_freeze(unsigned slot,const char *name);
extern int br_pp_target_commit_frozen(unsigned slot,const char *name);
extern void br_pp_target_cancel_frozen(void);
static char es_frozen_name[PS_NAME_BYTES];
static uint32_t es_quiet_since;
static uint8_t es_quiet_timing;
static void es_frozen_cancel(void) {
    br_pp_target_cancel_frozen();
    es_frozen_pending=0;
    br_message("SAVE CANCELLED");
}
static int es_frozen_quiet(void) {
    return !br_playing && !br_count_in && !br_hold_on && !br_save_pending &&
           !es.rec_pending && !fm1_in.buttons && !fm1_in.notes &&
           br_engine_quiet() && br_fx_quiet();
}
static void es_frozen_tick(void) {
    int slot=es_frozen_pending-1;
    if(br_midi_clock_enabled || es_project_fault || !br_pp_target_ready() || es_project_boot_state!=1u ||
       es.current!=slot || !es_slot_loadable(slot) || !br_header_title_equal(es_frozen_name,es_directory[slot].name)){
        es_frozen_cancel();return;
    }
    if(!es_frozen_quiet()){es_quiet_timing=0;return;}
    if(!es_quiet_timing){es_quiet_timing=1;es_quiet_since=fm1_ms;return;}
    if(fm1_ms-es_quiet_since<250u)return;
    es_storage_feedback("SAVING...");
    if(!es_frozen_quiet()){es_quiet_timing=0;return;}
    /* The bridge revalidates the destination under the project transaction.
     * The saved sound baseline comes from its snapshot, never the live edits. */
    uint32_t recording=br_recording;
    br_recording=0u;
    int rc=br_pp_target_commit_frozen((unsigned)slot,es_frozen_name);
    br_recording=recording;
    if(rc!=PFS_OK)br_pp_target_cancel_frozen();
    es_frozen_pending=0;
    if(es_write_result(rc,slot,es_frozen_name))br_message("SAVED");
}
#endif
static void es_quick_save(void) {
    es_record r;
#if BR_FROZEN_SAVE
    if(es_frozen_pending){es_frozen_cancel();return;}
#endif
    if(es.current<0){es_open();es.mode=3;return;}
    if(!es_slot_ready(es.current) || !es_slot_loadable(es.current)){es_open();es.mode=3;es_error("SELECT SLOT");return;}
    (void)es_latest(es.current,&r,0);
#if BR_FROZEN_SAVE
    if(br_playing || br_count_in) {
        if(br_midi_clock_enabled){es_error("STOP MIDI CLOCK");return;}
        if(br_count_in || br_save_pending){es_error("SAVE BUSY");return;}
        if(es_project_fault || !br_pp_target_ready() || es_project_boot_state!=1u){
            es_error("STORE LOCKED");return;
        }
        br_text_copy(es_frozen_name,r.name,sizeof es_frozen_name);
        int rc=br_pp_target_freeze((unsigned)es.current,es_frozen_name);
        if(rc!=PFS_OK){
            br_pp_target_cancel_frozen();
            es_error(rc==PFS_FULL?"STORE FULL":"SAVE BUSY");return;
        }
        es_frozen_pending=(uint8_t)(es.current+1);
        es_quiet_timing=0;
        if(es.mode)es_close();
        br_message("SAVE ON STOP");
        return;
    }
#endif
    if(es_write(es.current,r.name)){
        if(es.mode==1)es_close();
        br_message("SAVED");
    }
}
#include "instrument_project_ui.c"
