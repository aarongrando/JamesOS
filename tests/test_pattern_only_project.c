/* Pattern-only project round-trip, including all eleven independent snapshots. */
#include "pattern_project.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fixtures/project_v5_fixture.h"
static uint8_t source_arena[60000], target_arena[60000], work_arena[60000];
static uint8_t encoded[FM1_PROJECT_RECORD_MAX], wire[FM1_PROJECT_MAX], streamed[FM1_PROJECT_MAX];
static uint8_t session[FM1_PROJECT_SESSION], restored[FM1_PROJECT_SESSION], work_session[FM1_PROJECT_SESSION];
static br_pattern_snapshot live, clip, work_pattern, loaded, compare;
static br_pattern_bank bank, loaded_bank;
static fm1_pattern_song state, loaded_state;
static fm1_project_work work;
static fm1_project_source source;
static int valid(const uint8_t *p,size_t n,void *ctx) { (void)ctx; return n==FM1_PROJECT_SESSION && p[0]==0x42; }
static void fix_crc(uint8_t *w,size_t n){uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=(i>=12&&i<16)?0:w[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}c=~c;w[12]=(uint8_t)c;w[13]=(uint8_t)(c>>8);w[14]=(uint8_t)(c>>16);w[15]=(uint8_t)(c>>24);}
static int valid_v5(const uint8_t *p,size_t n,void *ctx) { (void)ctx; return n==FM1_PROJECT_SESSION && p[0]==0x42; }
static int read_at(void *ctx,uint32_t off,void *dst,uint32_t n) { size_t len=*(size_t *)ctx; if(off>len || n>len-off) return -1; memcpy(dst,wire+off,n); return 0; }
static void init_pattern(br_pattern_snapshot *p) {
 memset(p,0,sizeof *p); for(unsigned i=0;i<BR_PARTS;i++){p->length[i]=64;p->division[i]=1;}
 memset(p->synth_note,255,sizeof p->synth_note); memset(p->synth_velocity,255,sizeof p->synth_velocity);
 memset(p->kit_note,255,sizeof p->kit_note); memset(p->kit_pitch,255,sizeof p->kit_pitch);
}
/* Read slices out of order, including ones that cross record boundaries. */
static void source_slices(size_t len) {
 uint32_t seed=0x685afb39u;
 for(unsigned i=0;i<384;i++) {
  seed=1664525u*seed+1013904223u;
  uint32_t off=seed%(uint32_t)len, n=(seed>>16)%389u;
  if(n>len-off) n=(uint32_t)len-off;
  assert(!fm1_project_source_read(&source,off,streamed,n) && !memcmp(streamed,wire+off,n));
 }
 assert(!fm1_project_source_read(&source,(uint32_t)len,NULL,0));
 assert(fm1_project_source_read(&source,(uint32_t)len,streamed,1));
}
typedef struct { size_t len; unsigned calls,cut,rewinds; uint32_t end; } reader;
static int tracked_read(void *ctx,uint32_t off,void *dst,uint32_t n) {
 reader *r=ctx;
 if(++r->calls==r->cut) return -1;
 r->rewinds+=off<r->end;
 r->end=off+n;
 return read_at(&r->len,off,dst,n);
}
static int stream_load(reader *r) {
 return fm1_project_decode_stream(tracked_read,r,(uint32_t)r->len,valid,0,&work,restored,
                                  &loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state);
}
static void check_stream(size_t len) {
 uint8_t *rec=bank.arena+bank.offset[1];
 assert(source.direct==0x7fe);
 source_slices(len);
 assert(fm1_project_source_read(&source,source.offset[1]+5,rec,1));
 /* Shift the boundary between two zero runs. The decoded bytes, CRC and
  * stored length still match, but these are no longer canonical PSC3 bytes. */
 assert(bank.length[1]>19 && rec[18]==0x7f && rec[19]==0x46);
 rec[18]--; rec[19]++;
 assert(fm1_project_source_init(&source,session,&bank,&live,&state,valid,0,&work)==FM1_PROJECT_OK);
 assert(source.direct==0x7fc && source.total==len);
 assert(!fm1_project_source_read(&source,0,streamed,(uint32_t)len) && !memcmp(streamed,wire,len));
 source_slices(len);
 rec[18]++; rec[19]--;
 rec[8]^=1;
 assert(fm1_project_source_init(&source,session,&bank,&live,&state,valid,0,&work)==FM1_PROJECT_INVALID);
 rec[8]^=1;
 assert(fm1_project_source_init(&source,session,&bank,&live,&state,valid,0,&work)==FM1_PROJECT_OK);
 for(unsigned tight=0;tight<2;tight++) {
  /* With room for the whole body only the CRC pass needs a rewind. With
   * space for just the inactive bank, the active record uses stream reads. */
  work.arena_capacity=tight?bank.size:len-source.offset[0];
  reader run={.len=len};
  assert(stream_load(&run)==FM1_PROJECT_OK && (tight || run.rewinds==1));
  assert(!memcmp(&loaded,&live,sizeof live) && loaded_bank.size==bank.size);
  assert(!memcmp(target_arena,bank.arena,bank.size));
  loaded_bank.used=0; restored[0]=0; target_arena[0]=0; loaded.length[0]=0; loaded_state.used=0;
  for(unsigned cut=1;cut<=run.calls;cut++) {
   assert(stream_load(&(reader){.len=len,.cut=cut})==FM1_PROJECT_INVALID);
   assert(!loaded_bank.used && !restored[0] && !target_arena[0] && !loaded.length[0] && !loaded_state.used);
  }
  /* The memory codec also supports PSC2, but stream records require PSC3. */
  for(unsigned slot=0;slot<2;slot++) {
   uint8_t *version=wire+source.offset[slot]+5+3;
   *version=2; fix_crc(wire,len);
   assert(stream_load(&(reader){.len=len})==FM1_PROJECT_INVALID);
   *version=3; fix_crc(wire,len);
  }
 }
 work.arena_capacity=1;
 assert(stream_load(&(reader){.len=len})==FM1_PROJECT_FULL);
 for(unsigned slot=0;slot<2;slot++) {
  uint8_t *crc=wire+source.offset[slot]+5+8;
  *crc^=1; fix_crc(wire,len);
  assert(stream_load(&(reader){.len=len})==FM1_PROJECT_INVALID);
  *crc^=1; fix_crc(wire,len);
 }
 work.arena_capacity=sizeof work_arena;
}
/* Two distinct records of the same length, followed by a duplicate of the
 * second. Only a complete byte match may succeed in the exact-size arena. */
static void check_shared_stream(void) {
 size_t len=0;
 uint32_t seed=73;
 init_pattern(&live);
 fm1_pattern_song_init(&state);
 assert(br_pattern_bank_init(&bank,source_arena,sizeof source_arena)==BR_BANK_OK);
 clip=live;
 for(unsigned p=0;p<3;p++) for(unsigned j=0;j<64;j++) {
  seed=1664525u*seed+1013904223u;
  clip.step[p][j]=BR_NOTE_STEP(36+(seed>>26),64+((seed>>18)&63));
 }
 for(unsigned i=1;i<4;i++) {
  clip.step[0][0]=BR_NOTE_STEP(i==1?47:48,100);
  assert(br_pattern_bank_paste(&bank,i,&live,&clip,encoded,sizeof encoded)==BR_BANK_OK);
 }
 assert(bank.length[1]==bank.length[2] && bank.length[2]>FM1_PROJECT_ARRANGEMENT);
 assert(bank.offset[1]!=bank.offset[2] && bank.offset[2]==bank.offset[3]);
 state.used=bank.used;
 assert(fm1_project_encode(session,&bank,&live,&state,valid,0,&work,wire,sizeof wire,&len)==FM1_PROJECT_OK);
 assert(fm1_project_source_init(&source,session,&bank,&live,&state,valid,0,&work)==FM1_PROJECT_OK);
 assert(fm1_project_source_inactive_size(&source)==bank.size && source.total==len);
 assert(source.offset[2]!=source.offset[3]);
 assert(!fm1_project_source_read(&source,0,streamed,(uint32_t)len) && !memcmp(streamed,wire,len));
 work.arena_capacity=bank.size;
 assert(fm1_project_decode(wire,len,valid,0,&work,restored,&loaded_bank,target_arena,bank.size,
                           &loaded,&loaded_state)==FM1_PROJECT_OK);
 assert(loaded_bank.size==bank.size && loaded_bank.offset[2]==loaded_bank.offset[3]);
 reader run={.len=len};
 assert(stream_load(&run)==FM1_PROJECT_OK);
 assert(loaded_bank.size==bank.size && loaded_bank.offset[2]==loaded_bank.offset[3]);
 assert(!memcmp(target_arena,bank.arena,bank.size));
 loaded_bank.used=0; restored[0]=0; target_arena[0]=0;
 for(unsigned cut=1;cut<=run.calls;cut++) {
  assert(stream_load(&(reader){.len=len,.cut=cut})==FM1_PROJECT_INVALID);
  assert(!loaded_bank.used && !restored[0] && !target_arena[0]);
 }
 /* A mismatch in the last chunk must not be mistaken for an alias.
  * A damaged incoming record takes precedence over FULL. */
 wire[len-1]^=1; fix_crc(wire,len);
 assert(stream_load(&(reader){.len=len})==FM1_PROJECT_INVALID);
 memcpy(wire,streamed,len);
 work.arena_capacity--;
 assert(stream_load(&(reader){.len=len})==FM1_PROJECT_FULL);
 work.arena_capacity=sizeof work_arena;
}

int main(void) {
 size_t len=0; session[0]=0x42; init_pattern(&live); fm1_pattern_song_init(&state);
 /* Chord steps (instrument.h BR_STEP_CHORD_MASK) live in the step word: every pattern below copies these, and
  * the byte-exact comparisons after the round trips show the project format keeps them. */
 live.step[1][3]=BR_NOTE_STEP(60,100)|4u|7u<<5|11u<<10; live.step[2][63]=BR_NOTE_STEP(36,90)|BR_STEP_TIE|31u;
 assert(br_chord_word_valid(live.step[1][3]) && br_chord_word_valid(live.step[2][63]));
 assert(br_pattern_bank_init(&bank,source_arena,sizeof source_arena)==BR_BANK_OK);
 for(unsigned i=1;i<FM1_PATTERN_COUNT;i++) { clip=live; clip.step[0][i]=i+1; clip.synth_note[0][i]=(uint8_t)(48+i); assert(br_pattern_bank_paste(&bank,i,&live,&clip,encoded,sizeof encoded)==BR_BANK_OK); }
 state.used=bank.used; state.active=bank.active; assert(state.used==0x7ff);
 /* An arrangement with loops, SONG mode, LOOP end: saved with the project. */
 for(unsigned i=0;i<64;i++) assert(fm1_arr_insert(&state,(uint8_t)i,(uint8_t)((i*7)%11),(uint8_t)(i%16+1))==FM1_ARR_OK);
 assert(fm1_arr_loop_set(&state,3,5,4)==FM1_ARR_OK && fm1_arr_loop_set(&state,63,63,16)==FM1_ARR_OK);
 assert(fm1_arr_set_mode(&state,FM1_SONG_MODE_SONG)==FM1_ARR_OK && fm1_arr_set_end(&state,FM1_SONG_END_LOOP)==FM1_ARR_OK);
 work.compressed=encoded; work.compressed_capacity=sizeof encoded; work.session=work_session; work.arena=work_arena; work.arena_capacity=sizeof work_arena; work.pattern=&work_pattern;
 assert(fm1_project_encode(session,&bank,&live,&state,valid,0,&work,wire,sizeof wire,&len)==FM1_PROJECT_OK);
 assert(len>FM1_PROJECT_SESSION+FM1_PROJECT_HEADER_BYTES && wire[4]==FM1_PROJECT_ENVELOPE_VERSION && wire[5]==0 && wire[6]==FM1_PROJECT_HEADER_BYTES && !wire[19] && wire[20]==(uint8_t)FM1_PROJECT_SESSION && wire[21]==(uint8_t)(FM1_PROJECT_SESSION>>8) && !wire[22] && !wire[23]);
 assert(fm1_project_source_init(&source,session,&bank,&live,&state,valid,0,&work)==FM1_PROJECT_OK && source.total==len);
 for(uint32_t i=0;i<len;) { uint32_t n=(len-i>117)?117:(uint32_t)(len-i); assert(!fm1_project_source_read(&source,i,streamed+i,n)); i+=n; }
 assert(!memcmp(wire,streamed,len));
 check_stream(len);
 assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_OK);
 assert(!memcmp(session,restored,sizeof session) && loaded_bank.used==0x7ff && loaded_bank.active==0);
 assert(loaded_state.song_length==64 && loaded_state.loop_count==2 && loaded_state.mode==FM1_SONG_MODE_SONG && loaded_state.end==FM1_SONG_END_LOOP);
 assert(!memcmp(loaded_state.entry,state.entry,sizeof state.entry) && !memcmp(loaded_state.loop,state.loop,sizeof state.loop) && loaded_state.used==0x7ff);
 { static uint8_t mem_bank_arena[60000]; br_pattern_bank mb; br_pattern_snapshot ml; fm1_pattern_song ms; memset(&ms,0,sizeof ms);
   assert(fm1_project_decode(wire,len,valid,0,&work,restored,&mb,mem_bank_arena,sizeof mem_bank_arena,&ml,&ms)==FM1_PROJECT_OK);
   assert(!memcmp(ms.entry,state.entry,sizeof state.entry) && !memcmp(ms.loop,state.loop,sizeof state.loop) && ms.mode==1 && ms.end==1); }
 /* Save -> clear -> load: a cleared arrangement saves empty, and loading the first project restores it. */
 { static uint8_t wire2[FM1_PROJECT_MAX]; size_t len2=0; fm1_pattern_song cleared=state; assert(fm1_arr_clear(&cleared)==FM1_ARR_OK); cleared.mode=0; cleared.end=0;
   assert(fm1_project_encode(session,&bank,&live,&cleared,valid,0,&work,wire2,sizeof wire2,&len2)==FM1_PROJECT_OK);
   for(unsigned i=0;i<FM1_PROJECT_ARRANGEMENT;i++) assert(!wire2[FM1_PROJECT_HEADER_BYTES+FM1_PROJECT_SESSION+i]);
   assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_OK);
   assert(loaded_state.song_length==64 && loaded_state.mode==1); }
 /* A damaged arrangement (CRC fixed up) is refused, never misread. */
 { static uint8_t keep[FM1_PROJECT_MAX]; memcpy(keep,wire,len); wire[FM1_PROJECT_HEADER_BYTES+FM1_PROJECT_SESSION+16]=0x0b;
   { uint32_t c=~0u; for(size_t i=0;i<len;i++){c^=(i>=12&&i<16)?0:wire[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));} c=~c; wire[12]=(uint8_t)c;wire[13]=(uint8_t)(c>>8);wire[14]=(uint8_t)(c>>16);wire[15]=(uint8_t)(c>>24); }
   assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_INVALID);
   memcpy(wire,keep,len); }
 for(unsigned i=0;i<FM1_PATTERN_COUNT;i++){ assert(br_pattern_bank_copy(&loaded_bank,i,&loaded,&compare)==BR_BANK_OK); if(i==0) assert(!memcmp(&compare,&live,sizeof live)); else { clip=live; clip.step[0][i]=i+1; clip.synth_note[0][i]=(uint8_t)(48+i); assert(!memcmp(&compare,&clip,sizeof clip)); } }
 fm1_project_old_format_seen=0u; wire[4]=4; assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_INVALID && fm1_project_old_format_seen); /* envelope 4 = old project */
 wire[4]=FM1_PROJECT_ENVELOPE_VERSION+1u; fm1_project_old_format_seen=0u; assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_INVALID && !fm1_project_old_format_seen); wire[4]=FM1_PROJECT_ENVELOPE_VERSION;
 wire[len-1]^=1; assert(fm1_project_decode_stream(read_at,&len,(uint32_t)len,valid,0,&work,restored,&loaded_bank,target_arena,sizeof target_arena,&loaded,&loaded_state)==FM1_PROJECT_INVALID);
 /* A real version-5 project (written by b9ef12f, tests/fixtures/gen_v5_project.c.txt) loads exactly as
  * b9ef12f loads it, with an empty arrangement; saved again it is version 6. */
 { static uint8_t v5[sizeof v5_image]; static uint8_t arena2[60000]; size_t n5=sizeof v5_image; static fm1_pattern_song st;
   int pass;
   memcpy(v5,v5_image,n5); assert(v5[4]==5);
   static br_pattern_bank kb; static br_pattern_snapshot kl; static fm1_pattern_song ks; static uint8_t ksess[FM1_PROJECT_SESSION];
   for(pass=0;pass<3;pass++){
     if(pass==2){ kb=loaded_bank; kl=loaded; ks=st; memcpy(ksess,restored,sizeof ksess); }
     memset(restored,0,sizeof restored); memset(&loaded,0,sizeof loaded); memset(&loaded_bank,0,sizeof loaded_bank);
     memset(&st,0x5a,sizeof st); fm1_project_old_format_seen=0u;
     if(pass==0){ memcpy(wire,v5,n5); size_t l=n5; assert(fm1_project_decode_stream(read_at,&l,(uint32_t)l,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_OK); }
     else if(pass==1) assert(fm1_project_decode(v5,n5,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_OK);
     else { size_t l2=0; static uint8_t again[FM1_PROJECT_MAX];
       assert(fm1_project_encode(ksess,&kb,&kl,&ks,valid_v5,0,&work,again,sizeof again,&l2)==FM1_PROJECT_OK);
       assert(again[4]==FM1_PROJECT_ENVELOPE_VERSION && l2==n5+FM1_PROJECT_ARRANGEMENT);
       memset(&loaded,0,sizeof loaded); memset(restored,0,sizeof restored);
       assert(fm1_project_decode(again,l2,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_OK); }
     assert(!fm1_project_old_format_seen);
     assert(!memcmp(restored,v5_session,sizeof v5_session));
     assert(loaded_bank.used==V5_USED && loaded_bank.active==V5_ACTIVE && loaded_bank.size==sizeof v5_arena);
     for(unsigned i=0;i<11;i++) assert(loaded_bank.offset[i]==v5_offset[i] && loaded_bank.length[i]==v5_length[i]);
     assert(!memcmp(arena2,v5_arena,sizeof v5_arena) && !memcmp(&loaded,v5_live,sizeof v5_live));
     assert(st.used==V5_USED && st.active==V5_ACTIVE && st.queued==FM1_PATTERN_NONE);
     assert(!st.song_length && !st.loop_count && st.mode==FM1_SONG_MODE_PATTERN && st.end==FM1_SONG_END_STOP && !st.song_enabled);
   }
   /* Version 4 and older stay OLD FORMAT; a damaged v5 is refused, not old. */
   memcpy(v5,v5_image,n5); v5[4]=4; fix_crc(v5,n5); fm1_project_old_format_seen=0u;
   assert(fm1_project_decode(v5,n5,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_INVALID && fm1_project_old_format_seen);
   memcpy(v5,v5_image,n5); v5[n5-1]^=1; fm1_project_old_format_seen=0u;
   assert(fm1_project_decode(v5,n5,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_INVALID && !fm1_project_old_format_seen);
   assert(fm1_project_decode(v5_image,FM1_PROJECT_HEADER_BYTES+100u,valid_v5,0,&work,restored,&loaded_bank,arena2,sizeof arena2,&loaded,&st)==FM1_PROJECT_INVALID);
 }
 check_shared_stream();
 puts("pattern-only 11-pattern project and arrangement round-trip passed; real v5 project loads as b9ef12f did"); return 0;
}
