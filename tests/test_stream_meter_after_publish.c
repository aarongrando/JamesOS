/* Compare full mixer-finish output, meters and DSP state with the meter
 * moved after stream publication. The worker runs serially at simulated wait;
 * this checks the protocol but does not model concurrent CPU execution. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DINGHY_HOST 1
#define BR_ENABLE_PLAITS 1
#define BR_SOURCE_QUEUE_TEST 1
#define BR_LATE_COMPLETION_TEST 1
#define BR_C1_LATE_COMPLETION_TEST 1
uint32_t fm1_cpu1_worker_submit_fx_batch(void *, uint32_t *);
#include "../firmware/src/instrument_audio_unit.c"

volatile uint32_t br_ready;
volatile uint32_t fm1_cpu1_worker_uncontained_fault;
__thread uint32_t test_core_id;
uint32_t br_audio_source_test_parallel;
static fm1_cpu1_worker_mailbox_t test_mailbox;
static uint32_t test_mode, initial_meter, expected_meter, n_expected, meter_on, toggle_at_submit;
static void *test_job;
uint32_t fm1_cpu1_worker_available(void) { return test_mode != 0u; }
uint32_t fm1_cpu1_worker_submit_fx_batch(void *context, uint32_t *sequence)
{ test_job = context; *sequence = 7u;
#if BR_FX_STREAM_METER_AFTER_PUBLISH && (BR_COMP_FINISH_SUM_FOLD)
  assert(br_fx_meter_value[0] == initial_meter);
#else
  assert(br_fx_meter_value[0] == expected_meter);
#endif
  if (toggle_at_submit) br_fx_meter_enable(!meter_on);
  return test_mode == 2u ? FM1_CPU1_WORKER_OK : 1u; }
uint32_t fm1_cpu1_worker_wait(uint32_t sequence, uint32_t ticks, uint32_t *result)
{ (void)ticks; assert(sequence == 7u); assert(test_mode == 2u);
  assert(BR_FX_STREAM_LOAD_PRODUCED(&br_fx_finish_stream_job) == n_expected);
  assert(br_fx_meter_value[0] == expected_meter);
  *result = br_fx_worker_track_batch(test_job); return FM1_CPU1_WORKER_OK; }
uint32_t fm1_cpu1_worker_abort_hold_reset(void) { abort(); }
#if !BR_AUDIO_FUSION_ONLY_BUILD
/* The reconstruction fixture runs serially; decline asynchronous pipeline
 * worker jobs so the production code uses its normal serial fallback. */
uint32_t br_audio_fx_test_start(void *context) { (void)context; return 0u; }
uint32_t br_audio_fx_hybrid_test_start(uint32_t task_id, void *context)
{ (void)task_id; (void)context; return 0u; }
#endif
uint32_t br_audio_source_test_ticks(void) { return 0u; }
void br_audio_source_test_begin(uint32_t job) { (void)job; }
void br_audio_source_test_end(uint32_t job) { (void)job; }
void br_audio_source_test_reset(uint32_t count) { (void)count; }
uint32_t br_audio_source_test_start(void *queue) { (void)queue; abort(); }
uint32_t br_audio_source_test_join_ticks(uint32_t ticks) { (void)ticks; abort(); }
uint32_t br_audio_source_test_join(void) { abort(); }
uint32_t br_audio_source_test_done(uint32_t count)
{
    uint32_t i;
    for (i = 0u; i < count; ++i)
        if (br_audio_source_jobs[i].state != 2u) return 0u;
    return 1u;
}
const fm1_cpu1_worker_mailbox_t *br_audio_source_test_c1_mailbox(void)
{ return &test_mailbox; }
uint32_t br_audio_source_test_late_sequence(void) { return 0u; }

/* Host-only hooks at timing/validation boundaries; no simulated deadline
 * movement is needed in the reconstruction frame. */
void br_audio_source_test_validation_boundary(void) {}
void br_audio_source_test_join_boundary(void) {}
void br_audio_source_test_tail_boundary(void) {}
void br_audio_source_test_fixed_snapshot_boundary(void) {}
const fm1_cpu1_worker_mailbox_t *br_audio_source_test_late_mailbox(void) { return &test_mailbox; }


static uint64_t h = UINT64_C(1469598103934665603);
static void bytes(const void *ptr, size_t n) { const unsigned char *p=ptr; for(size_t i=0;i<n;++i) { h ^= p[i]; h *= UINT64_C(1099511628211); } }
static void word(uint32_t v) { for (unsigned i=0;i<4;++i) { h ^= (v>>(8*i))&255u; h *= UINT64_C(1099511628211); } }
int main(void) {
 static int32_t bus[BR_PARTS][BR_BLOCK], out[2*BR_BLOCK];
 const uint32_t sizes[]={1,16,63,127,BR_BLOCK};
 br_master.revision=2u;
 br_master.fx.filter=64u; br_master.fx.heat_type=BR_HEAT_WOW;
 br_master.fx.heat_amount=55u; br_master.fx.env_depth=0;
 memset(&br_gf,0,sizeof br_gf); br_master_fx_init();
 assert(br_master_state.wow != 0u);
 br_master_state.wow_tail=BR_BLOCK; br_master_state.wow_valid_samples=256u;
 for (uint32_t ch=0;ch<2;++ch) for (uint32_t i=0;i<256;++i)
   br_master_wow_line[ch][i]=(int32_t)((i*97u+ch*811u)%12000u)-6000;
 br_fx_meter_enable(1);
 for (uint32_t block=0; block<540; ++block) {
   uint32_t n=sizes[(block/9)%5], dry=(block/45)%2, silent=(block/90)%2;
   test_mode=block%3; n_expected=n; meter_on=(block/3)%2;
   toggle_at_submit=(block/6)%2;
   br_fx_meter_enable(meter_on);
   br_compressor_config_t c=BR_COMP_DEFAULTS;
   c.source=block%BR_COMP_SOURCE_COUNT; c.threshold=45; c.ratio=95;
   c.attack=20; c.release=70; c.makeup=12; c.mix=127;
   br_comp_snapshot(&c,2*(block+1));
   br_fx_comp_key_part=c.source==BR_COMP_ALL ? BR_PARTS : br_comp_source_part(c.source);
   ++br_fx_block_seq;
   br_gr_run=(block/18)%2; br_gr_out_seq=br_fx_block_seq; br_gr_cur=block&1u;
#if BR_FX_GLOBAL_DELAY
   /* Dual returns, delay alone and stale stamps all use these two rows. */
   br_gd_run=(block/12)%2;
   br_gd_out_seq=br_fx_block_seq-(block%11u==0u);
   br_gr_out_seq-=block%7u==0u;
#endif
   for (uint32_t i=0;i<n;++i) {
     br_gr_send[br_gr_cur^1u][BR_GR_WET_L_ROW][i]=(int32_t)(i*13u+333u);
     br_gr_send[br_gr_cur^1u][BR_GR_WET_R_ROW][i]=-(int32_t)(i*17u+777u);
   }
   for (uint32_t p=0;p<BR_PARTS;++p) {
     br_fx_track_silent_seq[p]=silent ? br_fx_block_seq : br_fx_block_seq-1;
     br_fx_job_kit[p]=(p==BR_DRUM_PART);
     for (uint32_t i=0;i<BR_BLOCK;++i) {
       bus[p][i]=silent ? 0 : (int32_t)((p+1)*4000 + i*7);
       if (br_fx_job_kit[p]) br_comp_key_row(p)[i]=bus[p][i];
       br_fx_track_stereo[p][i][0]=silent ? 0 : (int32_t)((p+1)*5000+i*9);
       br_fx_track_stereo[p][i][1]=silent ? 0 : -(int32_t)((p+1)*6000+i*11);
     }
   }
   for (uint32_t i=0;i<2*BR_BLOCK;++i) out[i]=(int32_t)(i*13u)-1700;
   initial_meter=br_fx_meter_value[0];
   uint32_t peak=silent ? 0 : (dry ? (4000+(n-1)*7)/4 : 6000+(n-1)*11);
   uint32_t fall=initial_meter>8 ? initial_meter-(initial_meter>>3) : 0;
   expected_meter=meter_on ? (peak>fall ? peak:fall) : initial_meter;
   br_fx_finish_block(bus,out,n,!dry && !br_comp_bypassed(),dry);
   assert(br_fx_meter_value[0]==expected_meter);
   for (uint32_t p=0;p<BR_PARTS;++p) word(br_fx_meter_value[p]);
   for (uint32_t i=0;i<2*n;++i) word((uint32_t)out[i]);
   word(br_comp_envelope); word(br_comp_hold_left); word(br_comp_gain_q15); word(br_comp_reduction_q15);
   word(br_comp_gain_target_from_q15); word(br_comp_gain_target_to_q15);
   word(br_comp_gain_target_phase); word(br_comp_gain_target_valid); word(br_comp_gain_target_reseed);
   bytes(&br_comp_cached,sizeof br_comp_cached);
   word(br_comp_cached_revision); word(br_comp_source_key); word(br_comp_initialized);
   word(br_comp_threshold_cached); word(br_comp_ratio_cached); word(br_comp_attack_cached);
   word(br_comp_release_cached); word(br_comp_hold_cached); word(br_comp_makeup_cached);
   word(br_comp_attack_recip_q16); word(br_comp_release_recip_q16);
   word(br_comp_threshold_recip_q24); word(br_comp_ratio_loss_q15);
   bytes(&br_master_state,sizeof br_master_state);
   bytes(&br_master_cached,sizeof br_master_cached);
   bytes(br_master_wow_line,sizeof br_master_wow_line);
 }
 printf("%016llx\n",(unsigned long long)h); return 0;
}
