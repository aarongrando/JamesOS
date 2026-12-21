#define FM1_CUT_FIXTURE 1
#include "test_pattern_fixed_runtime.c"
static br_session_t before_import;
static fm1_fixed_runtime_port port;
static int import_may_erase(void *ctx,uint32_t off) {(void)ctx;return pps_owner_may_erase(&runtime.owner[0],off)||pps_owner_may_erase(&runtime.owner[1],off);}
static uint8_t loan[PPS_MAX_PAYLOAD+2];
static size_t loan_size;
static int with_loan(void *ctx,int mode,fm1_project_adapter **a,
                     const fm1_project_adapter_ops **ops_out,uint32_t *token,
                     br_pattern_park_io **park,size_t *capacity) {
 int rc=port_begin(ctx,mode,a,ops_out,token,park,capacity);
 if(rc==1){
  memset(loan,0x55,sizeof loan);
  (*a)->work->compressed=loan+1;
  (*a)->work->compressed_capacity=loan_size;
 }
 return rc;
}
static void setup(void) {
 memset(&port,0,sizeof port);port.begin=with_loan;port.set_mode=port_mode;port.end=port_end;port.fence=port_fence;port.faulted=port_faulted;port.pair_state=port_state;port.certificate=port_cert;port.activate=port_activate;port.commit_slot=port_slot;port.role[0]=1;port.role[1]=2;port.role[2]=3;port.role[3]=4;port.named_slots=12;port.fixed_partition_auto=1;mutable_port=&port;
 memset(&realpark,0,sizeof realpark);init_runtime_fixture();parkops.may_erase=import_may_erase;assert(fm1_fixed_runtime_bind(&runtime,&port)==PFS_OK);assert(fm1_fixed_bridge_save(&runtime.bridge,0,"OLD")==PFS_OK);
}
static uint32_t test_crc(const uint8_t *p,unsigned n){uint32_t c=~0u;while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return ~c;}
static void test_put(uint8_t *p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void preview_matches(unsigned first, const fm1_project_list_entry *expected){
 fm1_project_list_entry entries[2], sentinel;
 memset(&sentinel,0x5a,sizeof sentinel);
 entries[1]=sentinel;
 for(unsigned i=0;i<FM1_PROJECT_LIST_PAGE;i++){
  assert(fm1_fixed_runtime_preview(&runtime,first+i,entries)==PFS_OK);
  assert(!memcmp(&entries[0],expected+i,sizeof entries[0]));
  assert(!memcmp(&entries[1],&sentinel,sizeof sentinel));
 }
}
static int fail_at, reads;
static int directory_read(void *ctx, uint32_t off, void *p, uint32_t n) {
 ++reads;
 return reads==fail_at ? -1 : raw_read(ctx,off,p,n);
}
static void check_scan(const char *expected) {
 char name[PS_NAME_BYTES];
 unsigned erases=raw_erases, writes=raw_writes;
 parkops.read_raw=directory_read;
 reads=fail_at=0;
 assert(fm1_fixed_runtime_scan(&runtime,0,name)==PFS_OK && !strcmp(name,expected));
 int calls=reads;
 loan_size=PPS_MAX_PAYLOAD-1;
 reads=0;
 assert(fm1_fixed_runtime_scan(&runtime,0,name)==PFS_OK && !strcmp(name,expected));
 assert(reads==calls);
 for(unsigned i=0;i<sizeof loan;i++)assert(loan[i]==0x55);
 loan_size=PPS_MAX_PAYLOAD;
 reads=0;
 assert(fm1_fixed_runtime_scan(&runtime,0,name)==PFS_OK && !strcmp(name,expected));
 assert(reads<calls && loan[0]==0x55 && loan[sizeof loan-1]==0x55 && !memcmp(loan+1,"PSC",3));
 calls=reads;
 /* A raw I/O failure latches the worker fence. Restart the simulated
  * runtime from the same healthy state for each interrupted read. */
 fm1_fixed_runtime healthy=runtime;
 assert(calls>0);
 for(fail_at=1;fail_at<=calls;fail_at++) {
  memset(name,0x5a,sizeof name); reads=0;
  assert(fm1_fixed_runtime_scan(&runtime,0,name)==FM1_PROJECT_ROLLBACK_FAILED);
  assert(runtime.bridge.fault && !runtime.bridge.busy && realpark.fenced);
  assert(br_pattern_park_faulted(&realpark));
  memset(&realpark,0,sizeof realpark);
  runtime=healthy;
  for(unsigned k=0;k<sizeof name;k++)assert(name[k]==0x5a);
 }
 assert(raw_erases==erases && raw_writes==writes);
 loan_size=0; parkops.read_raw=raw_read;
}
static int accept_record(void *ctx,pps_read_at read,void *rctx,uint32_t len) {
 (void)ctx; (void)read; (void)rctx; return len!=0;
}
static void check_pair(int read_state, int write_state) {
 pps_store s={.read=pair_rd,.program=pair_pg,.erase=pair_erase,.role={1,2,3,4},.validate=accept_record};
 assert(pps_pair_state(&s,0,pair_scratch,0)==read_state);
 assert(pps_pair_state(&s,0,pair_scratch,1)==write_state);
}
#if defined(BR_TEST_INSTRUMENT_AUDIO)
/* A named project with 1.1 settings must remain visible and loadable.
 * Listing the slot must leave the edited session and both copies alone. */
static void instrument_project(void) {
 fm1_project_list_entry page[FM1_PROJECT_LIST_PAGE];
 setup();
 br_midi_clock_enabled = br_midi_clock_hand = 1u;
 br_midi_clock_out = 0u;
 br_part[1].mod.lfo[0].target = BR_TARGET_MODEL;
 br_part[0].fx.delay_feedback = 51u;
 br_part[0].sound.delay = 72u;
 br_part[1].sound.delay = 46u;
 assert(fm1_fixed_bridge_save(&runtime.bridge,0,"CLOCK")==PFS_OK);
 br_midi_clock_enabled = br_midi_clock_hand = 0u;
 br_part[1].mod.lfo[0].target = BR_TARGET_OFF;
 br_part[0].fx.delay_feedback = br_part[0].sound.delay = br_part[1].sound.delay = 0u;
 assert(br_capture(&before_import));
 memcpy(pair_before,pair_flash,sizeof pair_flash);
 assert(fm1_fixed_runtime_list(&runtime,0,page)==PFS_OK);
 assert(page[0].state==FM1_LIST_PRESENT && !strcmp(page[0].name,"CLOCK"));
 preview_matches(0,page);
 assert(br_capture(&target_factory) && !memcmp(&target_factory,&before_import,sizeof before_import));
 assert(!memcmp(pair_before,pair_flash,sizeof pair_flash));
 assert(fm1_fixed_bridge_load(&runtime.bridge,0)==PFS_OK);
 assert(br_midi_clock_enabled && br_midi_clock_hand && !br_midi_clock_out);
 assert(br_part[1].mod.lfo[0].target==BR_TARGET_MODEL);
 assert(br_part[0].fx.delay_feedback==51u);
 assert(br_part[0].sound.delay==72u && br_part[1].sound.delay==46u);
 puts("named project keeps clock mode, MODEL and both global delay sends through listing and load");
}
#endif
int main(void){
 fm1_project_list_entry out[FM1_PROJECT_LIST_PAGE], before[FM1_PROJECT_LIST_PAGE];
 unsigned erases,writes; setup(); assert(br_capture(&before_import));
 memcpy(pair_before,pair_flash,sizeof pair_flash);erases=raw_erases;writes=raw_writes;
 check_pair(PS_OK,PS_OK);
 check_scan("OLD");
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK);
 preview_matches(0,out);
 assert(out[0].state==FM1_LIST_PRESENT&&!strcmp(out[0].name,"OLD"));
 for(unsigned i=1;i<6;i++)assert(out[i].state==FM1_LIST_EMPTY);
 assert(fm1_fixed_runtime_list(&runtime,6,out)==PFS_OK);
 preview_matches(6,out);
 for(unsigned i=0;i<6;i++)assert(out[i].state==FM1_LIST_EMPTY);
 assert(raw_erases==erases&&raw_writes==writes&&!memcmp(pair_before,pair_flash,sizeof pair_flash));
 assert(br_capture(&target_factory)&&!memcmp(&before_import,&target_factory,sizeof before_import));
 loan_size=PPS_MAX_PAYLOAD;
 assert(fm1_fixed_bridge_save(&runtime.bridge,0,"NEW")==PFS_OK);
 assert(loan[0]==0x55 && loan[sizeof loan-1]==0x55);
 loan_size=0;
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK&&out[0].state==FM1_LIST_PRESENT&&!strcmp(out[0].name,"NEW"));
 preview_matches(0,out);
 check_pair(PS_OK,PS_OK);
 check_scan("NEW");
 test_put(pair_flash+PS_SECTOR+28,1);test_put(pair_flash+PS_SECTOR+88,test_crc(pair_flash+PS_SECTOR,88));
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK&&out[0].state==FM1_LIST_UNAVAILABLE); /* equal generations */
 check_pair(PS_CORRUPT,PS_CORRUPT);
 preview_matches(0,out);
 memcpy(pair_flash,pair_before,sizeof pair_flash); /* restore one-copy fixture */
 pair_flash[2u*PS_SECTOR+256]=0x42; /* erased header, torn data */
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK&&out[1].state==FM1_LIST_UNAVAILABLE);
 preview_matches(0,out);
 pair_flash[PS_SECTOR+32]=0; /* unknown sibling never shown as empty */
 check_pair(PS_OK,PS_CORRUPT);
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK&&out[0].state==FM1_LIST_UNAVAILABLE);
 preview_matches(0,out);
 pair_flash[PS_SECTOR+32]=255;pair_flash[256]^=1; /* payload CRC mismatch */
 check_pair(PS_CORRUPT,PS_CORRUPT);
 assert(fm1_fixed_runtime_list(&runtime,0,out)==PFS_OK&&out[0].state==FM1_LIST_UNAVAILABLE);
 preview_matches(0,out);
 memset(out,0x5a,sizeof out);memcpy(before,out,sizeof out);independent_authority=0;
 assert(fm1_fixed_runtime_list(&runtime,0,out)==FM1_PROJECT_BUSY&&!memcmp(out,before,sizeof out));
 assert(fm1_fixed_runtime_preview(&runtime,11,out)==FM1_PROJECT_BUSY&&!memcmp(out,before,sizeof out));
 independent_authority=1;
 assert(fm1_fixed_runtime_preview(&runtime,12,out)==PFS_INVALID&&!memcmp(out,before,sizeof out));
 assert(fm1_fixed_runtime_preview(&runtime,0,(fm1_project_list_entry *)(void *)&runtime)==PFS_INVALID);
 assert(fm1_fixed_runtime_list(&runtime,7,out)==PFS_INVALID);
 assert(fm1_fixed_runtime_list(&runtime,0,(fm1_project_list_entry *)(void *)&runtime)==PFS_INVALID);
#if defined(BR_TEST_INSTRUMENT_AUDIO)
 instrument_project();
#endif
 puts("project listing: CRC, erased sectors, foreign siblings, busy and read-only passed");return 0;
}
