/* Parameter locks: the pattern's lock table, playback at the step boundary, and both panels:
 * HOME pressed with SEQ held pins the step keys; there a held step and a knob lock that parameter,
 * OCT- removes, the step LEDs show locked steps. */
#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
static void tick(void){++fm1_ms;br_app_tick();}
static void bdown(uint32_t b){fm1_in.buttons|=1u<<b;host_pressed|=1u<<b;tick();}
static void bup(uint32_t b){fm1_in.buttons&=~(1u<<b);host_released|=1u<<b;tick();}
static void press(uint32_t k){fm1_in.notes|=1u<<k;host_note_pressed|=1u<<k;tick();}
static void release(uint32_t k){fm1_in.notes&=~(1u<<k);tick();}
static void turn(uint32_t k,int32_t n){host_encoder[ENC_KNOB1+k]+=n;tick();}
static uint32_t white(uint32_t step){
    for(uint32_t k=0;k<27;k++) if(!br_black_key(k) && br_key_place(k)==step) return k;
    assert(0); return 0;
}
static uint32_t led(uint32_t k){tick();return host_led_level_state[KEY_LED(k)];}
static uint32_t locks(void){
    uint32_t n=0;
    if(BR_PLOCK_LIVE[BR_PLOCK_MAX]!=BR_PLOCK_MAGIC) return 0;
    for(uint32_t i=0;i<BR_PLOCK_MAX;i++) n+=BR_PLOCK_LIVE[i]!=0xffffffffu;
    return n;
}
static void render(uint32_t blocks){
    int32_t out[BR_BLOCK*2u];
    while(blocks--){memset(out,0,sizeof out);assert(app_audio(out,BR_BLOCK)==FM1_AUDIO_RENDER_OK);}
}
int main(void){
    volatile br_sound_t *s;
    br_app_init();fm1_ms=3000;tick();
    br_ui.part=0;s=&br_part[0].sound;br_part[0].length=32u;

    /* ---- the table ---- */
    memset((void*)br_seq_kit_note,255,sizeof br_seq_kit_note);
    assert(!locks() && !br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,0u),0));
    /* an old pattern's voice numbers in these bytes are no locks */
    for(uint32_t i=0;i<256u;i++) ((uint8_t*)BR_PLOCK_LIVE)[i]=(uint8_t)(i&7u);
    assert(!br_plock_apply(BR_PLOCK_LIVE,0u,0) && !br_plock_apply(BR_PLOCK_LIVE,3u,0));
    assert(br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),6u,(uint32_t)-100) && locks()==1u);   /* the first lock clears them */
    assert(br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),0u,90u) && br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(3u,63u),3u,128u));
    assert(br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),0u,91u) && locks()==3u);                 /* a second value replaces */
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),0)==0x41u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(3u,63u),0)==8u);
    assert(!br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,62u),0) && !br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(1u,63u),0));
    { volatile br_sound_t *t=&br_part[2].sound,*k=&br_part[BR_DRUM_PART].sound; uint32_t aux=k->plaits_aux;
      br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),t); assert(t->timbre==91u && t->filter_env_depth==-100);
      br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(3u,63u),k); assert(k->gate==128u && k->plaits_aux==aux); }   /* the kit's fourth knob is GATE */
    br_plock_clear(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,63u),0xffu); assert(locks()==1u);
    br_plock_clear(BR_PLOCK_LIVE,3u<<6u,0xc0u); assert(!locks());
    for(uint32_t i=0;i<63u;i++) assert(br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(i&3u,i>>2u),i&7u,i));
    assert(locks()==63u && !br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,40u),7u,1u));   /* full */
    assert(br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,0u),0u,5u) && locks()==63u);     /* an existing lock still changes */
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(2u,15u),0)==0x40u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(3u,63u),0)==0u);   /* (key 0xff is no free entry) */
    /* the track's locks move with its steps when it is shifted, and go when it is cleared */
    memset((void*)br_seq_kit_note,255,sizeof br_seq_kit_note);
    br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,31u),4u,9u); br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(1u,31u),4u,9u);
    br_sequence_shift_track(0u,1); assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,0u),0)==16u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(1u,31u),0)==16u);
    br_sequence_shift_track(0u,-1); assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,31u),0)==16u);
    br_sequence_clear_track(0u); assert(locks()==1u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(1u,31u),0)==16u);
    memset((void*)br_seq_kit_note,255,sizeof br_seq_kit_note);

    /* ---- playback: a step's locks set the track's parameters, with or without a note; steps without
     * locks leave them where they are ---- */
    for(uint32_t i=0;i<BR_STEPS;i++) br_part[0].step[i]=0u;
    br_part[0].step[4]=BR_NOTE_STEP(60u,100u);
    br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,2u),4u,20u);     /* an empty step: FILTER 20 */
    br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,6u),4u,99u);     /* another empty step: FILTER 99 */
    br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,6u),6u,(uint32_t)-33);
    br_part[0].revision++; s->filter=70u; s->filter_env_depth=0; br_part[0].revision++;
    { uint32_t fired=br_plock_fired, guard=0u;
      render(2u); br_playing=1u;
      while(br_step_pos[0]!=1u && ++guard<4000u) render(1u);
      assert(guard<4000u && s->filter==70u && fired==br_plock_fired);
      while(br_step_pos[0]!=2u && ++guard<4000u) render(1u);
      assert(s->filter==20u && br_plock_fired==fired+1u); render(1u); assert(br_cached_sound[0].filter==20u);
      while(br_step_pos[0]!=5u && ++guard<4000u) render(1u);
      assert(s->filter==20u && br_plock_fired==fired+1u);       /* the note on step 5 played with it and reset nothing */
      while(br_step_pos[0]!=6u && ++guard<4000u) render(1u);
      assert(s->filter==99u && s->filter_env_depth==-33); render(1u); assert(br_cached_sound[0].filter_env_depth==-33);
      while(br_step_pos[0]!=9u && ++guard<4000u) render(1u);
      assert(guard<4000u && s->filter==99u);
      br_playing=0u; render(2u); }
    memset((void*)br_seq_kit_note,255,sizeof br_seq_kit_note);

#if !BR_PRODUCT_SMK37
    /* ---- the panel ---- */
    br_ui.page=BR_PAGE_HOME;br_ui.screen[BR_PAGE_HOME]=0u;tick();
    bdown(BTN_SEQ);bup(BTN_SEQ);assert(br_seq_grid_page() && !br_plock_pin);
    /* a tap of SEQ on the grid opens its settings as before; back to the grid */
    bdown(BTN_SEQ);bup(BTN_SEQ);assert(br_ui.screen[BR_PAGE_SEQ]==1u && !br_plock_pin);
    bdown(BTN_SEQ);bup(BTN_SEQ);assert(br_seq_grid_page());
    /* HOME without SEQ: the keys play, nothing is pinned */
    bdown(BTN_HOME);bup(BTN_HOME);assert(br_ui.page==BR_PAGE_HOME && !br_plock_pin && !br_plock_keys());
    /* SEQ held, HOME: HOME opens with the step keys pinned, and releasing SEQ opens nothing */
    bdown(BTN_SEQ);assert(br_seq_grid_page());
    bdown(BTN_HOME);bup(BTN_HOME);bup(BTN_SEQ);
    assert(br_ui.page==BR_PAGE_HOME && !br_ui.screen[BR_PAGE_HOME] && br_plock_keys() && !br_ui.screen[BR_PAGE_SEQ]);
    assert(!strcmp(br_oct_hint(),"STEP + KNOB: LOCK"));
    /* a knob with no step held is the plain knob */
    { uint32_t was=s->timbre; turn(0,2); assert(s->timbre!=was && !locks()); }
    /* a held step plays no note; the knob locks its parameter there */
    press(white(5u));assert(!br_ui.held_note[white(5u)] && !locks());
    turn(0,3);assert(locks()==1u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,5u),0)==1u);
    { uint32_t at=s->timbre; turn(1,-4);
      assert(locks()==2u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,5u),0)==3u && s->timbre==at);
      release(white(5u));
      turn(0,-20);assert(s->timbre!=at && locks()==2u);          /* released: the knob no longer locks */
      press(white(5u));assert(s->timbre==at);release(white(5u)); /* pressing the step brings its values */
    }
    /* the second page, a signed value, empty steps; with two keys down the last pressed is the step */
    bdown(BTN_HOME);bup(BTN_HOME);assert(br_home_filter_page() && br_plock_keys());
    press(white(6u));turn(2,-7);release(white(6u));
    press(white(3u));press(white(9u));turn(2,-1);release(white(9u));
    turn(2,-1);assert(locks()==4u);                              /* the first key is still down, but it is not the step */
    release(white(3u));
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,6u),0)==0x40u && br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,9u),0)==0x40u && !br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,3u),0));
    press(white(9u));
    { int32_t depth=s->filter_env_depth; assert(depth<0);
      release(white(9u));turn(2,30);assert(s->filter_env_depth!=depth);
      press(white(9u));assert(s->filter_env_depth==depth);release(white(9u)); }
    /* LEDs: a note BRIGHT, a locked step MID, beat starts MID, the rest DIM */
    br_part[0].step[7]=BR_NOTE_STEP(60u,100u);br_part[0].step[4]=0u;
    assert(led(white(7u))==FM1_LED_BRIGHT && led(white(5u))==FM1_LED_HALF && led(white(6u))==FM1_LED_HALF);
    assert(led(white(9u))==FM1_LED_HALF && led(white(10u))==FM1_LED_DIM && led(white(0u))==FM1_LED_MID && led(white(1u))==FM1_LED_DIM);
    br_ui.part=1u;assert(led(white(5u))==FM1_LED_DIM);br_ui.part=0u;   /* another track has none */
    /* OCT+ with no step held: the next bank of steps */
    bdown(BTN_OCT_UP);bup(BTN_OCT_UP);assert(br_ui.step_bank==1u && led(white(5u))==FM1_LED_DIM);
    press(white(0u));turn(0,1);release(white(0u));assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,16u),0)==0x10u && locks()==5u);
    bdown(BTN_OCT_DOWN);bup(BTN_OCT_DOWN);assert(!br_ui.step_bank);
    /* a held step and OCT-: its locks go, nothing else moves */
    { int8_t octave=br_ui.octave;
      press(white(5u));bdown(BTN_OCT_DOWN);bup(BTN_OCT_DOWN);release(white(5u));
      assert(locks()==3u && !br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,5u),0) && br_ui.octave==octave && !br_ui.step_bank);
      assert(led(white(5u))==FM1_LED_DIM); }
    /* the grid shows them too */
    bdown(BTN_SEQ);bup(BTN_SEQ);assert(br_seq_grid_page() && !br_plock_pin);
    assert(led(white(6u))==FM1_LED_HALF && led(white(5u))==FM1_LED_DIM && led(white(7u))==FM1_LED_BRIGHT);
    /* a lock on a beat start shows as a lock, and its own marker returns when the lock goes */
    assert(led(white(4u))==FM1_LED_MID && br_plock_put(BR_PLOCK_LIVE,BR_PLOCK_KEY(br_ui.part,4u),0u,9u) && led(white(4u))==FM1_LED_HALF);
    br_plock_clear(BR_PLOCK_LIVE,BR_PLOCK_KEY(br_ui.part,4u),0xffu);assert(led(white(4u))==FM1_LED_MID);
    /* the pin is over: HOME's keys play again */
    bdown(BTN_HOME);bup(BTN_HOME);assert(!br_plock_keys());
    press(white(5u));assert(br_ui.held_note[white(5u)]);release(white(5u));
    { uint32_t n=locks(); turn(0,2); assert(locks()==n); }
#else
    br_ui.page=BR_PAGE_HOME;br_ui.screen[BR_PAGE_HOME]=0u;tick();
    bdown(BTN_SEQ);bdown(BTN_HOME);bup(BTN_HOME);bup(BTN_SEQ);
    assert(br_plock_keys() && !br_ui.screen[BR_PAGE_HOME] && !strcmp(br_oct_hint(),"PAD + KNOB: LOCK"));
    press(white(5u));assert(br_ui.held_note[white(5u)]);release(white(5u));
    br_smk_lock_pads(0,32);turn(0,2);assert(!locks()); /* carried from another page */
    br_smk_lock_pads(32,32);br_control_turn(1,1);assert(!locks()); /* remote edit */
    turn(0,3);assert(locks()==1u);
    uint32_t at=s->timbre;
    br_smk_lock_pads(0,0);turn(0,-10);assert(s->timbre!=at);
    br_smk_lock_pads(32,0);assert(s->timbre==at && !br_smk_lock_held());
    bdown(BTN_HOME);bup(BTN_HOME);assert(br_home_filter_page() && br_plock_keys());
    br_smk_lock_pads(32,32);turn(2,-2);host_encoder[ENC_HOME1+1]+=2;tick();
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,5u),0)==0x43u);
    br_smk_lock_pads(64,96);turn(1,1);br_smk_lock_pads(0,32);turn(3,1);
    assert(locks()==4u); /* releasing the second pad does not re-arm the first */
    br_smk_lock_pads(32,32);bdown(BTN_OCT_DOWN);br_smk_lock_pads(0,0);bup(BTN_OCT_DOWN);
    assert(locks()==1u && !br_ui.step_bank);
    bdown(BTN_OCT_UP);bup(BTN_OCT_UP);assert(br_ui.step_bank==1u);
    br_smk_lock_pads(1,1);turn(0,1);
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(0u,16u),0)==0x10u);
    br_smk_track_turn(1);br_smk_lock_pads(0,1);turn(2,1);assert(locks()==2u);
    br_part[1].length=8u;br_smk_lock_pads(256,256);turn(1,1);assert(locks()==2u);
    br_smk_track_turn(2);assert(br_ui.part==BR_DRUM_PART);
    br_smk_lock_pads(2,2);host_encoder[ENC_HOME1+3]+=2;tick();
    assert(br_plock_apply(BR_PLOCK_LIVE,BR_PLOCK_KEY(BR_DRUM_PART,1u),0)==8u);
    bdown(BTN_SEQ);bup(BTN_SEQ);assert(!br_plock_keys() && br_seq_grid_page());
    br_smk_lock_pads(0,2);bdown(BTN_HOME);bup(BTN_HOME);bdown(BTN_HOME);bup(BTN_HOME);
    assert(br_ui.screen[BR_PAGE_HOME]==4u && !br_plock_keys());
#endif
    puts("PASS: parameter locks: table, playback, step keys pinned on HOME, lock, clear, LEDs");
    return 0;
}
