#define FM1_PAIR_STREAM_HOST_TEST 1
#define BR_SAVE_FAST_LIST_TEST 1
#define DINGHY_HOST 1
#define BR_FROZEN_SAVE 1
#define BR_MIDI_CLOCK 1
static void feedback_sync(void);
#define ES_STORAGE_FEEDBACK_SYNC() feedback_sync()
#define FM1_START_NOTE_TEST 1
#define DINGHY_DEVICE_SAVE_TEST 1
#define FM1_PATTERN_TARGET 1
#define FM1_PATTERN_PROJECT_TARGET 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
volatile fm1_start_note_t fm1_start_note;
volatile unsigned fm1_project_old_format_seen;   /* pattern_project.c is not linked here */
#undef main
#include <assert.h>
static int scan_result=PFS_EMPTY, save_result=PFS_OK, load_result=PFS_OK, init_result=PFS_OK;
static int saves, loads, inits, ready_state=1, recover_result=FM1_PROJECT_SAFE_EMPTY;
int br_pp_target_scan(unsigned s, char name[13]) { assert(!br_diagnostic_restore_in_progress && s<12); if(scan_result==PFS_OK) strcpy(name,"TEST"); return scan_result; }
int br_pp_target_save(unsigned s,const char *name) { assert(!br_diagnostic_restore_in_progress && s<12 && name[0]); ++saves; return save_result; }
int br_pp_target_load(unsigned s) { assert(!br_diagnostic_restore_in_progress && s<12); ++loads; return load_result; }
int br_pp_target_ready(void) { return ready_state; }
int br_pp_target_recover(int *slot) { (void)slot; return recover_result; }
int br_pp_target_init_project(void) { assert(!br_diagnostic_restore_in_progress); ++inits; return init_result; }
#ifdef BR_SAVE_FAST_LIST_TEST
static int fast_calls, fast_result=PFS_OK;
int br_pp_target_preview(unsigned slot, fm1_project_list_entry *out) {
 assert(slot<12u && !br_recording); ++fast_calls;
 out->state=slot==0u?FM1_LIST_PRESENT:slot==11u?FM1_LIST_UNAVAILABLE:FM1_LIST_EMPTY;
 strcpy(out->name,"PREVIEW");
 return fast_result;
}
#endif

static void tick(void){++fm1_ms;br_app_tick();}
static void tap(unsigned k){fm1_in.buttons|=1u<<k;host_pressed|=1u<<k;tick();fm1_in.buttons&=~(1u<<k);host_released|=1u<<k;tick();}
static void knob(int n){host_encoder[ENC_KNOB1]+=n;tick();}
static void knob2(int n){host_encoder[ENC_KNOB2]+=n;tick();}
/* The UI owns timing and confirmation. The bridge owns the snapshot and
 * readback. Here a frozen tempo stands in for its complete payload. */
static int frozen, request_count, commit_count, cancel_count, saved_bpm;
static int freeze_result=PFS_OK, commit_result=PFS_OK, restart_on_feedback;
int br_pp_target_freeze(unsigned slot,const char *name) {
    assert(!es_frozen_pending && br_playing && slot==0u && !strcmp(name,"TEST"));
    assert(!br_diagnostic_restore_in_progress && !frozen);
    ++request_count;
    if(freeze_result==PFS_OK)frozen=(int)br_bpm;
    return freeze_result;
}
int br_pp_target_commit_frozen(unsigned slot,const char *name) {
    assert(es_frozen_pending==1 && slot==0u && !strcmp(name,"TEST"));
    assert(frozen && !br_playing && !br_count_in && !br_hold_on && !br_recording && !br_save_pending);
    assert(br_engine_quiet() && br_fx_quiet() && !br_diagnostic_restore_in_progress);
    assert(!fm1_start_note.save_verified && strcmp(br_ui.message,"SAVED"));
    ++commit_count;
    if(commit_result==PFS_OK){saved_bpm=frozen;frozen=0;}
    return commit_result;
}
void br_pp_target_cancel_frozen(void) { ++cancel_count; frozen=0; }
static void feedback_sync(void) {
    lcd_sync();
    if(restart_on_feedback){br_playing=1;restart_on_feedback=0;}
}
static void quick(void) {
    fm1_in.buttons|=1u<<BTN_REC;host_pressed|=1u<<BTN_REC;tick();
    tap(BTN_SAVE);
    fm1_in.buttons&=~(1u<<BTN_REC);host_released|=1u<<BTN_REC;tick();
}
static void check_reader(int pending) {
    rd_msg_t m;rd_begin(&m);rd_screen(&m);m.b[m.n]=0;
    assert(!!strstr((char *)m.b+6,"SAVE ON STOP. SLOT 1")==pending);
}
static void frozen_checks(void) {
    int prev=saves,reads=fast_calls;
    br_app_init();fm1_ms=14000;es_project_boot_state=1u;es.current=0;
    es_directory[0].state=1;strcpy(es_directory[0].name,"TEST");
    br_intro_until=0;br_bpm=119;br_playing=1;br_recording=1;fm1_start_note.save_verified=0;
    tap(BTN_SAVE);tap(BTN_SAVE);
    assert(!es.mode && es_frozen_pending==1 && br_playing && br_recording && frozen==119);
    assert(!strcmp(br_ui.message,"SAVE ON STOP") && !jcp_hands_on());
    check_reader(1);assert(host_led_level_state[BTN_SAVE]==FM1_LED_BRIGHT);
    tap(BTN_ENV);assert(br_ui.page==BR_PAGE_ENV && es_frozen_pending);
    knob(1);assert(br_ui.edit_key!=0xffffffffu && br_playing && br_recording);
    tap(BTN_SAVE);
    assert(!es.mode && es_frozen_pending && !strcmp(br_ui.message,"REC+" BR_PANEL_SAVE " TO CANCEL"));
    /* The disk stays after transient messages expire and vanishes on cancel. */
    fm1_ms+=2000u;for(int i=0;i<60;i++)tick();
    static uint16_t row[24*240];
    memcpy(row,fb,sizeof row);
    quick();
    assert(!es.mode && !es_frozen_pending && !frozen && !strcmp(br_ui.message,"SAVE CANCELLED"));
    assert(br_recording && br_playing && request_count==1 && cancel_count==1);
    check_reader(0);assert(host_led_level_state[BTN_SAVE]==FM1_LED_DIM);
    for(int i=0;i<60;i++)tick();
    unsigned pixels=0;
    for(int y=0;y<24;y++)for(int x=173;x<190;x++)pixels+=row[y*240+x]!=fb[y*240+x];
    assert(pixels>20);
    quick();assert(es_frozen_pending && frozen==119);
    br_bpm=123;br_playing=0;tick();
    /* USB project operations are blocked between stop and commit.
     * Reading the live session and changing pages remain available. */
    for(unsigned cmd=0x51;cmd<=0x52;cmd++){
        uint8_t arg=0;jcp_handle(0,0,cmd,&arg,1);assert(jcp_out[6]==JCP_BUSY);
    }
    { uint8_t arg[]={0,0,1};jcp_handle(0,0,0x60,arg,3);assert(jcp_out[6]==JCP_OK); }
    { uint8_t arg[]={0,0,BR_PAGE_HOME,0};jcp_handle(0,0,0x42,arg,4);assert(jcp_out[6]==JCP_OK); }
    assert(fast_calls==reads && saves==prev && frozen==119 && br_recording && !fm1_start_note.save_verified);
    fm1_ms+=248u;tick();assert(!commit_count);
    br_playing=1;tick();fm1_ms+=500;tick();assert(!commit_count && es_frozen_pending);
    br_playing=0;br_count_in=1;tick();fm1_ms+=500;tick();assert(!commit_count && br_count_in);
    br_count_in=0;br_hold_on=1;tick();fm1_ms+=500;tick();assert(!commit_count && br_hold_on);
    br_hold_on=0;br_save_pending=1;es_frozen_tick();fm1_ms+=500;es_frozen_tick();
    assert(!commit_count && br_save_pending);br_save_pending=0;
    br_fx_track[0].tail_samples=100000u;tick();fm1_ms+=500;tick();
    assert(!commit_count && !br_fx_quiet());br_fx_track[0].tail_samples=0u;
    tick();restart_on_feedback=1;fm1_ms+=249u;tick();
    assert(!commit_count && es_frozen_pending && br_playing);
    br_playing=0;fm1_ms=UINT32_MAX-100u;tick();fm1_ms+=248u;tick();assert(!commit_count);
    tick();
    assert(commit_count==1 && saved_bpm==119 && br_bpm==123 && br_recording && !es_frozen_pending);
    assert(!strcmp(br_ui.message,"SAVED") && fm1_start_note.save_verified);
    fm1_ms+=500u;tick();assert(commit_count==1 && saves==prev);
    fm1_start_note.save_verified=0;br_playing=1;
    br_midi_clock_enabled=1;quick();
    assert(!es_frozen_pending && !strcmp(br_ui.message,"STOP MIDI CLOCK") && br_playing);
    br_midi_clock_enabled=0;quick();br_midi_clock_enabled=1;tick();
    assert(!es_frozen_pending && !frozen);br_midi_clock_enabled=0;
    quick();es.current=1;tick();assert(!es_frozen_pending && !frozen);es.current=0;
    quick();es_directory[0].state=5;tick();assert(!es_frozen_pending && !frozen);
    quick();assert(!es_frozen_pending && es.mode==3);es_close();es_directory[0].state=1;
    quick();strcpy(es_directory[0].name,"CHANGED");tick();
    assert(!es_frozen_pending && !frozen);strcpy(es_directory[0].name,"TEST");
    quick();ready_state=0;tick();assert(!es_frozen_pending && !frozen);ready_state=1;
    freeze_result=FM1_PROJECT_BUSY;quick();assert(!es_frozen_pending && !frozen);
    freeze_result=PFS_OK;
    const int status[]={PFS_FULL,FM1_PROJECT_WORKING_FAILED,FM1_PROJECT_ROLLBACK_FAILED};
    const char *error[]={"STORE FULL","SAVED; WORK SAVE FAILED","RECOVERY NEEDED"};
    for(int i=0;i<3;i++){
        commit_result=status[i];br_playing=1;es_directory[0].state=1;
        quick();br_playing=0;tick();fm1_ms+=249u;tick();
        assert(!es_frozen_pending && !frozen && br_recording && !fm1_start_note.save_verified);
        assert(commit_count==2+i && !strcmp(br_ui.message,error[i]));
        if(i==1)assert(!es_directory[0].state);
    }
    assert(es_project_fault && saves==prev && fast_calls==reads);
    puts("QuickSave snapshot controls, navigation, reader, quiet timing, cancellation and readback passed");
}
int main(void){
 br_app_init();fm1_start_note.storage=FM1_START_STORAGE_OK;fm1_ms=2000;es_project_boot_state=1;es.current=0;es_directory[0].state=1;strcpy(es_directory[0].name,"PROJECT OLD");
#ifdef BR_SAVE_FAST_LIST_TEST
 { es_record preview; memset(es_directory,0,sizeof es_directory); es.mode=3; es.slot=0; br_recording=1u;
   es_scan_tick(); assert(fast_calls==1 && es_directory[0].state==5 && !es_slot_ready(0) && br_recording);
   assert(es_latest(0,&preview,0) && !strcmp(preview.name,"PREVIEW"));
   br_playing=1;
   assert(es_latest(0,&preview,0) && !strcmp(preview.name,"PREVIEW"));
   br_playing=0;
   for(int i=1;i<5;i++)es_scan_tick();
   assert(fast_calls==5 && es_directory[4].state==6 && !es_slot_ready(4) && !es_latest(4,&preview,0));
   assert(!es_directory[5].state && !es_directory[6].state);
   es_scan_tick(); assert(es_directory[0].state==2 && es_slot_ready(0) && br_recording);
   es.slot=11; es_scan_tick(); assert(fast_calls==6 && es_directory[11].state==7 && !es_slot_ready(11));
   es.slot_purpose=1; es_confirm();
   assert(es.mode==3 && !loads && !saves && es_directory[11].state==2 && br_recording);
   for(int i=1;i<=6;i++)if(i!=3){es.mode=i;es_scan_tick();}
   assert(fast_calls==6);
   es.mode=3; es.slot=9; br_playing=1; es_scan_tick();
   assert(fast_calls==6 && !es_directory[9].state);
   assert(es_latest(9,&preview,0) && !strcmp(preview.name,"STOP TO SCAN"));
   ready_state=0;
   assert(es_latest(9,&preview,0) && !strcmp(preview.name,"LOCKED"));
   ready_state=1;
   assert(!es_latest(4,&preview,0));
   assert(br_playing && br_recording);
   br_playing=0;
   assert(es_latest(9,&preview,0) && !strcmp(preview.name,"SCANNING"));
   fast_result=PFS_IO; es_scan_tick(); assert(es_directory[9].state==2 && br_recording);
   fast_result=FM1_PROJECT_ROLLBACK_FAILED; es_scan_tick();
   assert(es_project_fault && br_recording); es_project_fault=0;fast_result=PFS_OK;es.error[0]=0;
   memset(es_directory,0,sizeof es_directory); es.mode=0; br_recording=0u; es_directory[0].state=1; strcpy(es_directory[0].name,"PROJECT OLD");
 }
#endif
 /* Exercise the shift chord through the real device SAVE / REC latch path. */
 { br_ui.page=BR_PAGE_SEQ; br_ui.screen[BR_PAGE_SEQ]=0u; br_ui.part=0u;
   br_part[0].length=4u; br_part[0].step[3]=BR_NOTE_STEP(72u,100u); br_recording=0u;
   fm1_in.buttons|=1u<<BTN_OCT_UP;host_pressed|=1u<<BTN_OCT_UP;tick();
   fm1_in.buttons|=1u<<BTN_REC;host_pressed|=1u<<BTN_REC;tick();
   fm1_in.buttons&=~(1u<<BTN_REC);host_released|=1u<<BTN_REC;tick();
   fm1_in.buttons&=~(1u<<BTN_OCT_UP);host_released|=1u<<BTN_OCT_UP;tick();
   assert(BR_STEP_NOTE(br_part[0].step[0])==72u && !br_recording && !es.rec_pending);
   fm1_in.buttons|=1u<<BTN_REC;host_pressed|=1u<<BTN_REC;tick();
   fm1_in.buttons|=1u<<BTN_OCT_DOWN;host_pressed|=1u<<BTN_OCT_DOWN;tick();
   fm1_in.buttons&=~(1u<<BTN_OCT_DOWN);host_released|=1u<<BTN_OCT_DOWN;tick();
   assert(BR_STEP_NOTE(br_part[0].step[3])==72u && !br_recording);
   fm1_in.buttons|=1u<<BTN_OCT_DOWN;host_pressed|=1u<<BTN_OCT_DOWN;tick();
   fm1_in.buttons&=~(1u<<BTN_OCT_DOWN);host_released|=1u<<BTN_OCT_DOWN;tick();
   assert(BR_STEP_NOTE(br_part[0].step[2])==72u && !br_recording);
   fm1_in.buttons|=1u<<BTN_OCT_UP;host_pressed|=1u<<BTN_OCT_UP;tick();
   fm1_in.buttons&=~(1u<<BTN_OCT_UP);host_released|=1u<<BTN_OCT_UP;tick();
   fm1_in.buttons&=~(1u<<BTN_REC);host_released|=1u<<BTN_REC;tick();
   assert(BR_STEP_NOTE(br_part[0].step[3])==72u && !br_recording && !es.rec_pending);
   br_recording=1u;
   fm1_in.buttons|=1u<<BTN_OCT_UP;host_pressed|=1u<<BTN_OCT_UP;tick();
   fm1_in.buttons|=1u<<BTN_REC;host_pressed|=1u<<BTN_REC;tick();
   fm1_in.buttons&=~(1u<<BTN_REC);host_released|=1u<<BTN_REC;tick();
   fm1_in.buttons&=~(1u<<BTN_OCT_UP);host_released|=1u<<BTN_OCT_UP;tick();
   assert(BR_STEP_NOTE(br_part[0].step[0])==72u && br_recording && !es.rec_pending);
   br_recording=0u;
   br_ui.page=BR_PAGE_HOME;
 }
 tap(BTN_SAVE);assert(es.mode==1 && es.action==0);tap(BTN_OCT_UP);assert(es.mode==1&&!saves && !fm1_start_note.save_verified);
 tap(BTN_SAVE);assert(es.mode==0&&saves==1&&es.current==0&&!strcmp(es_directory[0].name,"PROJECT OLD") && fm1_start_note.save_verified==1);
 tap(BTN_SAVE);knob(1);assert(es.action==1);tap(BTN_SAVE);assert(es.mode==3&&es.slot_purpose==0);
 es_directory[1].state=1;strcpy(es_directory[1].name,"OTHER");knob(1);assert(es.slot==1);tap(BTN_SAVE);assert(es.mode==4&&!strcmp(es.name,"OTHER       "));
 knob(1);assert(es.cursor==0 && es.name[0]=='P' && es_knob_active==0u);knob(-1);assert(es.name[0]=='O');
 knob2(1);assert(es.cursor==1 && es.name[1]=='T' && es_knob_active==1u);knob2(-1);assert(es.cursor==0);
 tap(BTN_OCT_UP);assert(es.mode==4 && saves==1);tap(BTN_SAVE);assert(es.mode==6&&saves==1);
 tap(BTN_SAVE);assert(es.mode==5&&saves==1);tap(BTN_SAVE);assert(es.mode==0&&saves==2&&es.current==1);
 tap(BTN_SAVE);knob(1);tap(BTN_SAVE);es_directory[2].state=2;knob(1);tap(BTN_SAVE);assert(es.mode==4&&!memcmp(es.name,"SLOT 03",7));
 tap(BTN_SAVE);assert(es.mode==6);save_result=FM1_PROJECT_WORKING_FAILED;fm1_start_note.save_verified=0;tap(BTN_SAVE);
 assert(es.mode==4&&es.current==1&&!strcmp(es.error,"SAVED; WORK SAVE FAILED")&&saves==3 && !fm1_start_note.save_verified);save_result=PFS_OK;
 tap(BTN_PLAY);assert(es.mode==4&&br_playing);tap(BTN_PLAY);assert(es.mode==4&&!br_playing);
 tap(BTN_HOME);tap(BTN_SAVE);knob(2);assert(es.action==2);tap(BTN_SAVE);assert(es.mode==3&&es.slot_purpose==1);
 tap(BTN_OCT_UP);assert(es.mode==3&&!loads);es_directory[0].state=1;es.slot=0;tap(BTN_SAVE);assert(es.mode==2&&es.pending==1);
 knob(1);tap(BTN_SAVE);assert(loads==1&&es.mode==0&&es.current==0);
 tap(BTN_SAVE);knob(3);assert(es.action==3);tap(BTN_SAVE);assert(es.mode==2&&es.pending==2);knob(2);tap(BTN_SAVE);assert(es.mode==0&&!inits);
 /* Simultaneous mode+SAVE cancels, and REC+SAVE still quick-saves. */
 tap(BTN_SAVE);{uint32_t buttons=(1u<<BTN_HOME)|(1u<<BTN_SAVE),up=0;es_input(&buttons,&up,0);assert(es.mode==0&&saves==3);}
 fm1_in.buttons|=1u<<BTN_REC;host_pressed|=1u<<BTN_REC;tick();tap(BTN_SAVE);fm1_in.buttons&=~(1u<<BTN_REC);host_released|=1u<<BTN_REC;tick();assert(saves==4&&!br_recording);
 /* Holding SAVE cannot generate another edge. */
 fm1_in.buttons|=1u<<BTN_SAVE;host_pressed|=1u<<BTN_SAVE;tick();assert(es.mode==1);for(int i=0;i<5;i++)tick();assert(es.mode==1&&saves==4);fm1_in.buttons&=~(1u<<BTN_SAVE);host_released|=1u<<BTN_SAVE;tick();
 /* A sounding stopped instrument is silenced by SAVE without altering the session. */
 { br_session_t before,after; int32_t audio[BR_BLOCK*2u]={0};
   es_close(); br_ui.part=0; br_ui.page=BR_PAGE_HOME; br_hold_on=0; br_recording=0; br_playing=0;
   br_part[0].sound.reverb=127u; br_part[0].revision++;
   br_key_down(0u,1); for(int i=0;i<12;i++){memset(audio,0,sizeof audio);assert(app_audio(audio,BR_BLOCK)==FM1_AUDIO_RENDER_OK);}
   assert(!br_engine_quiet() || !br_fx_quiet()); assert(br_capture(&before));
   es_open(); assert(es.mode==1); assert(br_engine_quiet() && br_fx_quiet()); assert(br_capture(&after));
   assert(!memcmp(&before,&after,sizeof before)); assert(!br_diagnostic_restore_in_progress);
   es_close(); br_key_down(1u,1); memset(audio,0,sizeof audio);assert(app_audio(audio,BR_BLOCK)==FM1_AUDIO_RENDER_OK);
   assert(!br_engine_quiet()); br_playing=1; es_open(); assert(br_playing && !br_engine_quiet()); es_close(); br_playing=0; br_key_up(1u);
   assert(br_quiescent_transaction_begin()); assert(!es_silence_for_save()); br_quiescent_transaction_end();
   es.current=0;es_directory[0].state=1; br_playing=1;
   assert(es_write(0,"TEST") && !br_playing && br_engine_quiet() && br_fx_quiet());   /* playing: SAVE stops and saves */
   br_key_down(2u,1); memset(audio,0,sizeof audio);assert(app_audio(audio,BR_BLOCK)==FM1_AUDIO_RENDER_OK);
   assert(es_write(0,"TEST") && br_engine_quiet() && br_fx_quiet());
 }
 /* Error notices last exactly two seconds longer, including quick-save
  * failures where no SAVE menu is open; ordinary messages are unchanged. */
 { br_app_init();fm1_ms=10000u;br_bpm=120u;es_project_boot_state=1u;
   es.current=0;es_directory[0].state=1;strcpy(es_directory[0].name,"PROJECT OLD");
   br_message("NORMAL");uint32_t normal=br_ui.message_until-fm1_ms;
   es_error("STORE FULL");assert(br_ui.message_until-fm1_ms==normal+2000u);
   save_result=PFS_FULL;es_quick_save();assert(!strcmp(br_ui.message,"STORE FULL"));
   assert(br_ui.message_until-fm1_ms==normal+2000u);save_result=PFS_OK;
 }
 /* Incompatible slots remain visible and require explicit overwrite. */
 { int prior=saves;br_app_init();fm1_ms=12000u;es_project_boot_state=0u;
   recover_result=FM1_PROJECT_FOREIGN_WORKING;assert(br_project_target_recover()==FM1_PROJECT_FOREIGN_WORKING&&es_project_boot_state==1u);
   es_directory[3].state=3;es.slot=3;es.current=-1;es.mode=4;strcpy(es.name,"REPLACED");
   es_confirm();assert(es.mode==5&&saves==prior);es_confirm();assert(saves==prior+1&&es_directory[3].state==1);
 }
 frozen_checks();
 puts("SAVE menu navigation, silence and failure notice timing passed");return 0;
}
