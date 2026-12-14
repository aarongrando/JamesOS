#define DINGHY_HOST 1
#define main host_unused_main
#include "../firmware/src/dinghy.c"
#undef main
#include <assert.h>
static void audio(void) { int32_t out[BR_BLOCK*2u] = {0}; assert(app_audio(out, BR_BLOCK) == FM1_AUDIO_RENDER_OK); }
static void on(uint32_t p, uint32_t n, uint32_t v) { br_engine_note_on(p,n,v); audio(); }
static void off(uint32_t p, uint32_t n) { br_engine_note_off(p,n); audio(); }
int main(void) {
 br_app_init(); fm1_ms=2000u;
 /* INIT may be polyphonic. Exercise last-note priority in MONO. */
 br_part[0].sound.voice_mode=1u; br_part[0].revision+=2u;
 on(0,60,40); assert(br_env[0].note==60);
 on(0,64,90); assert(br_env[0].note==64);
 off(0,64); assert(br_env[0].note==60 && br_env[0].velocity==40 && br_env[0].stage != BR_ENV_RELEASE);
 off(0,60); assert(br_env[0].stage==BR_ENV_RELEASE || br_env[0].stage==BR_ENV_OFF);
 on(0,60,40); on(0,64,90); on(0,67,110); off(0,64);
 assert(br_env[0].note==67); off(0,67); assert(br_env[0].note==60);
 on(0,64,90); br_start_note(0,72,100,0); off(0,64); assert(br_env[0].note==60);
 br_env[0].stage=BR_ENV_OFF; on(0,67,110); br_env[0].stage=BR_ENV_OFF; off(0,67); assert(br_env[0].note==60);
 on(1,55,80); on(0,62,70); off(0,62); assert(br_env[0].note==60 && br_env[1].note==55);
 on(0,60,100); off(0,60); assert(br_env[0].note==60 && br_env[0].stage!=BR_ENV_RELEASE);
 off(0,60); assert(br_env[0].stage==BR_ENV_RELEASE || br_env[0].stage==BR_ENV_OFF);
 br_engine_part_off(1); audio(); assert(br_live_count[1]==0);
 br_midi(0x90,48,33); audio(); br_midi(0x90,52,99); audio(); br_midi(0x80,52,0); audio();
 assert(br_env[0].note==48 && br_env[0].velocity==33);
 br_midi(0x80,48,0); audio();
 br_ui.page=BR_PAGE_HOME; br_ui.part=0; br_arp_on=0; br_hold_on=0;
 br_key_down(0,1); audio(); {uint32_t n=br_env[0].note; br_key_down(2,1); audio(); br_key_up(2); audio(); assert(br_env[0].note==n); br_key_up(0); audio();}
 /* A release and re-press can both occur between UI snapshots. The scanner
    reports the new press with the key still down; the old note must end. */
 br_engine_part_off(0); audio(); br_ui.previous_keys=0; fm1_in.notes=0;
 fm1_in.notes=1u; host_note_pressed=1u; br_app_tick(); audio();
 assert(br_live_count[0]==1 && br_live_notes[0][0].count==1);
 host_note_pressed=1u; br_app_tick(); audio();
 assert(br_live_count[0]==1 && br_live_notes[0][0].count==1);
 fm1_in.notes=0; br_app_tick(); audio();
 assert(br_live_count[0]==0);
 /* A re-press and release can both happen before the next snapshot. */
 fm1_in.notes=1u; host_note_pressed=1u; br_app_tick(); audio();
 fm1_in.notes=0; host_note_pressed=1u; br_app_tick(); audio();
 assert(br_live_count[0]==0);
 /* A simultaneous MIDI note at the same pitch remains held independently. */
 br_midi(0x90,53,80); audio();
 fm1_in.notes=1u; host_note_pressed=1u; br_app_tick(); audio();
 host_note_pressed=1u; br_app_tick(); audio();
 fm1_in.notes=0; br_app_tick(); audio();
 assert(br_live_count[0]==1 && br_live_notes[0][0].count==1);
 br_midi(0x80,53,0); audio(); assert(br_live_count[0]==0);
 /* Two note-ons of one MIDI note before its note-offs: the first strike ends when the second begins,
    and nothing stays held when both note-offs have come. */
 br_engine_part_off(0); audio();
 br_midi(0x90,60,80); audio(); br_midi(0x90,60,80); audio();
 assert(br_live_count[0]==1 && br_live_notes[0][0].count==1);
 br_midi(0x80,60,0); audio(); br_midi(0x80,60,0); audio();
 assert(br_live_count[0]==0);
 /* A MIDI note whose note-off never came: the next press of that key ends it, and its own note-off ends the press. */
 br_midi(0x90,61,80); audio();
 br_midi(0x90,61,80); audio(); br_midi(0x80,61,0); audio();
 assert(br_live_count[0]==0);
 br_midi(0x90,61,80); audio(); br_midi(0x80,61,0); audio();
 assert(br_live_count[0]==0);
 /* HOLD: a key pressed again while another key is down must not leave a hold behind when HOLD goes off. */
 br_ui.page=BR_PAGE_HOME; br_ui.part=0; br_arp_on=0; br_hold_on=1;
 br_key_down(0,1); audio(); br_key_down(2,1); audio(); br_key_up(2); audio();
 br_key_down(2,1); audio(); br_key_up(2); audio(); br_key_up(0); audio();
 br_hold_toggle(); audio();
 assert(!br_hold_on && br_live_count[0]==0);
 /* A MIDI note that sounds, then ARP is switched on and the same note is struck again without a
    note-off in between: the two note-offs must leave no voice sounding and nothing in the arpeggiator. */
 br_ui.part=0; assert(!br_arp_on);
 br_midi(0x90,57,80); audio(); assert(br_live_count[0]==1);
 br_arp_toggle(); assert(br_arp_on);
 br_midi(0x90,57,80); audio(); assert(br_arp_keys[0].count==1);
 br_midi(0x80,57,0); audio();
 br_midi(0x80,57,0); audio();
 assert(br_arp_keys[0].count==0);
 assert(br_live_count[0]==0);
 /* A note that only ever went to the arpeggiator still leaves it on its note-off, and sounds no voice. */
 br_midi(0x90,59,80); audio(); assert(br_arp_keys[0].count==1 && br_live_count[0]==0);
 br_midi(0x80,59,0); audio(); assert(br_arp_keys[0].count==0 && br_live_count[0]==0);
 br_arp_toggle(); assert(!br_arp_on);
 puts("PASS: mono last-note priority, duplicates, reset, MIDI and keyboard"); return 0;
}
