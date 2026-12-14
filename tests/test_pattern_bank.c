#include "pattern_bank.h"
#include "pattern_storage_codec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static br_pattern_bank bank;
static br_pattern_snapshot live, work, clip, expect0, expect1, before;
static uint8_t arena[18000], backup[18000], encoded[2*sizeof(br_pattern_snapshot)+12];
static uint32_t rng=999;
static void random_data(void *p,size_t n) { uint8_t *v=p; while(n--) { rng=rng*1664525u+1013904223u; *v++=(uint8_t)(rng>>24); } }
static void shared_records(void) {
    const size_t worst=sizeof live+(sizeof live+63)/64+12;
    memset(&live,0,sizeof live);
    expect0=live;
    expect1=live; expect1.step[0][3]=42;
    assert(br_pattern_bank_init(&bank,arena,sizeof arena)==BR_BANK_OK);
    assert(br_pattern_bank_paste(&bank,1,&live,&expect0,encoded,sizeof encoded)==BR_BANK_OK);
    size_t one=bank.size;
    bank.capacity=one;
    assert(br_pattern_bank_paste(&bank,2,&live,&expect0,encoded,sizeof encoded)==BR_BANK_OK);
    assert(br_pattern_bank_store(&bank,3,&expect0,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.size==one && bank.offset[1]==bank.offset[2] && bank.offset[1]==bank.offset[3]);
    assert(br_pattern_bank_verify(&bank)==BR_BANK_OK);

    /* A shared target releases no room. A new record must fit in full.
     * Switching to a clone of live, however, can reuse exactly those bytes. */
    br_pattern_bank saved=bank;
    memcpy(backup,arena,sizeof arena);
    assert(br_pattern_bank_store(&bank,2,&expect1,encoded,sizeof encoded)==BR_BANK_FULL);
    assert(br_pattern_bank_paste(&bank,2,&live,&expect1,encoded,sizeof encoded)==BR_BANK_FULL);
    live=expect1;
    assert(br_pattern_bank_select(&bank,2,&live,&work,encoded,sizeof encoded)==BR_BANK_FULL);
    assert(!memcmp(&saved,&bank,sizeof bank) && !memcmp(backup,arena,sizeof arena));
    assert(!memcmp(&live,&expect1,sizeof live));
    live=expect0;
    assert(br_pattern_bank_select(&bank,2,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.active==2 && bank.size==one && bank.offset[0]==bank.offset[3] && !bank.length[2]);
    bank.capacity=one+worst-1;
    assert(br_pattern_bank_prepare(&bank,3,&live,&work,sizeof encoded)==BR_BANK_FULL);
    bank.capacity++;
    assert(br_pattern_bank_prepare(&bank,3,&live,&work,sizeof encoded)==BR_BANK_OK);
    assert(br_pattern_bank_cancel(&bank)==BR_BANK_OK);
    assert(bank.size==one && !memcmp(backup,arena,sizeof arena));
    assert(br_pattern_bank_prepare(&bank,3,&live,&work,sizeof encoded)==BR_BANK_OK);
    random_data(&live,sizeof live); before=live;
    assert(br_pattern_bank_commit(&bank,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&expect0,sizeof live) && bank.active==3);
    assert(br_pattern_bank_copy(&bank,2,&live,&clip)==BR_BANK_OK && !memcmp(&clip,&before,sizeof clip));

    /* Detach one of two aliases, then remove the earlier record. Moving
     * the compressed clipboard and the remaining aliases must preserve both. */
    bank.capacity=sizeof arena;
    assert(br_pattern_bank_clip_copy(&bank,2,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(br_pattern_bank_store(&bank,0,&expect1,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.offset[0]!=bank.offset[1]);
    assert(br_pattern_bank_copy(&bank,1,&live,&clip)==BR_BANK_OK && !memcmp(&clip,&expect0,sizeof clip));
    assert(br_pattern_bank_store(&bank,1,&expect1,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.offset[0]==bank.offset[1] && br_pattern_bank_verify(&bank)==BR_BANK_OK);
    assert(br_pattern_bank_clip_paste(&bank,4,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.offset[4]==bank.offset[2] && bank.clip_offset!=bank.offset[4]);
    assert(br_pattern_bank_copy(&bank,4,&live,&clip)==BR_BANK_OK && !memcmp(&clip,&before,sizeof clip));

    /* A partial overlap, a hole or clipboard alias remains malformed. */
    saved=bank;
    bank.length[1]--;
    assert(br_pattern_bank_verify(&bank)==BR_BANK_INVALID);
    bank=saved; bank.size++;
    assert(br_pattern_bank_verify(&bank)==BR_BANK_INVALID);
    bank=saved; bank.clip_offset=bank.offset[4];
    assert(br_pattern_bank_verify(&bank)==BR_BANK_INVALID);
    bank=saved; arena[bank.offset[1]+8]^=1;
    assert(br_pattern_bank_verify(&bank)==BR_BANK_CORRUPT);
    assert(br_pattern_bank_copy(&bank,0,&live,&clip)==BR_BANK_CORRUPT);
    assert(br_pattern_bank_copy(&bank,1,&live,&clip)==BR_BANK_CORRUPT);
}

/* The model has a private uncompressed value for every slot. Check all of
 * them after each mutation, including failed operations in a crowded bank. */
static void shared_stress(void) {
    static br_pattern_snapshot value[8];
    unsigned slot[11]={0}, copied=0, have_clip=0, active=0, used=1, failed=0, shares=0;
    for(unsigned i=1;i<8;i++) random_data(&value[i],i==7?sizeof live:i*153);
    assert(br_pattern_bank_init(&bank,arena,6200)==BR_BANK_OK);
    live=value[0];
    for(unsigned step=0;step<700;step++) {
        unsigned r;
        random_data(&r,sizeof r);
        unsigned dest=r%11, v=(r>>8)%8, op=(r>>16)%6;
        br_pattern_bank saved=bank;
        memcpy(backup,arena,sizeof arena);
        int rc;
        if(op==0 || op==1) {
            if(op==0)
                rc=br_pattern_bank_select(&bank,dest,&live,&work,encoded,sizeof encoded);
            else if(dest==active)
                continue;
            else {
                rc=br_pattern_bank_prepare(&bank,dest,&live,&work,sizeof encoded);
                if(rc==BR_BANK_OK) {
                    if(!(used&(1u<<dest))) slot[dest]=slot[active];
                    slot[active]=v; live=value[v];
                    rc=br_pattern_bank_commit(&bank,&live,&work,encoded,sizeof encoded);
                    assert(rc==BR_BANK_OK);
                }
            }
            if(rc==BR_BANK_OK) {
                if(op==0 && !(used&(1u<<dest))) slot[dest]=slot[active];
                active=dest;
            }
        } else if(op==2 || op==3) {
            rc=op==2?br_pattern_bank_paste(&bank,dest,&live,&value[v],encoded,sizeof encoded)
                    :br_pattern_bank_store(&bank,dest,&value[v],encoded,sizeof encoded);
            if(rc==BR_BANK_OK) slot[dest]=v;
        } else if(op==4) {
            rc=br_pattern_bank_clip_copy(&bank,dest,&live,&work,encoded,sizeof encoded);
            if(rc==BR_BANK_OK) { copied=slot[dest]; have_clip=1; }
        } else {
            rc=br_pattern_bank_clip_paste(&bank,dest,&live,&work,encoded,sizeof encoded);
            if(rc==BR_BANK_OK) { assert(have_clip); slot[dest]=copied; }
        }
        if(rc==BR_BANK_OK) used|=1u<<dest;
        else {
            assert(rc==BR_BANK_FULL || rc==BR_BANK_INVALID);
            assert(!memcmp(&saved,&bank,sizeof bank) && !memcmp(backup,arena,sizeof arena));
            failed++;
        }
        assert(bank.active==active && bank.used==used && !memcmp(&live,&value[slot[active]],sizeof live));
        assert(br_pattern_bank_verify(&bank)==BR_BANK_OK);
        for(unsigned i=0;i<11;i++) if(used&(1u<<i)) {
            assert(br_pattern_bank_copy(&bank,i,&live,&clip)==BR_BANK_OK);
            assert(!memcmp(&clip,&value[slot[i]],sizeof clip));
            if(i!=active) for(unsigned j=0;j<i;j++) if(j!=active && (used&(1u<<j))) {
                assert((bank.offset[i]==bank.offset[j])==(slot[i]==slot[j]));
                shares+=slot[i]==slot[j];
            }
        }
    }
    assert(shares && failed);
}

int main(void) {
    size_t old_size; uint16_t old_used;
    memset(&live,0,sizeof live); live.length[0]=16; live.synth_note[2][37]=55;
    assert(br_pattern_bank_init(&bank,arena,sizeof arena)==BR_BANK_OK);
    assert(br_pattern_bank_select(&bank,1,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.active==1 && bank.used==3);
    assert(live.synth_note[2][37]==55); expect0=live;
    live.synth_note[2][37]=78; live.kit_retrig[22][3]=17; expect1=live;
    assert(br_pattern_bank_select(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&expect0,sizeof live));
    assert(br_pattern_bank_copy(&bank,1,&live,&clip)==BR_BANK_OK);
    assert(!memcmp(&clip,&expect1,sizeof clip));
    assert(br_pattern_bank_paste(&bank,2,&live,&clip,encoded,sizeof encoded)==BR_BANK_OK);
    assert(br_pattern_bank_select(&bank,2,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&expect1,sizeof live));
    assert(br_pattern_bank_copy(&bank,0,&live,&clip)==BR_BANK_OK);
    assert(br_pattern_bank_paste(&bank,2,&live,&clip,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&expect0,sizeof live));
    /* Preparing a queued switch reserves worst-case outgoing space, not the
     * currently small encoded value; no bank state changes on preflight. */
    before=live; old_size=bank.size; old_used=bank.used; memcpy(backup,arena,sizeof arena);
    assert(br_pattern_bank_prepare(&bank,0,&live,&work,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&work,&expect0,sizeof work));
    assert(br_pattern_bank_select(&bank,0,&live,&clip,encoded,sizeof encoded)==BR_BANK_INVALID);
    assert(br_pattern_bank_paste(&bank,1,&live,&clip,encoded,sizeof encoded)==BR_BANK_INVALID);
    assert(br_pattern_bank_cancel(&bank)==BR_BANK_OK);
    assert(br_pattern_bank_prepare(&bank,0,&live,&work,sizeof live+(sizeof live+63u)/64u+11u)==BR_BANK_FULL);
    assert(bank.active==2 && bank.size==old_size && bank.used==old_used && !memcmp(backup,arena,sizeof arena));
    assert(br_pattern_bank_select(&bank,3,&live,&work,encoded,1)==BR_BANK_FULL);
    assert(!memcmp(&before,&live,sizeof live) && bank.size==old_size && bank.used==old_used && bank.active==2);
    assert(!memcmp(backup,arena,sizeof arena));
    arena[bank.offset[0]+8]^=1; memcpy(backup,arena,sizeof arena);
    assert(br_pattern_bank_select(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_CORRUPT);
    assert(!memcmp(&before,&live,sizeof live) && bank.size==old_size && bank.used==old_used && bank.active==2);
    assert(!memcmp(backup,arena,sizeof arena)); arena[bank.offset[0]+8]^=1;
    assert(br_pattern_bank_select(&bank,0,&live,&live,encoded,sizeof encoded)==BR_BANK_INVALID);
    /* A full arena cannot lose edits or mutate earlier entries. */
    assert(br_pattern_bank_init(&bank,arena,200)==BR_BANK_OK);
    random_data(&live,sizeof live); before=live; memcpy(backup,arena,200);
    assert(br_pattern_bank_prepare(&bank,1,&live,&work,sizeof encoded)==BR_BANK_FULL);
    assert(br_pattern_bank_select(&bank,1,&live,&work,encoded,sizeof encoded)==BR_BANK_FULL);
    assert(bank.active==0 && bank.used==1 && !bank.size && !memcmp(&before,&live,sizeof live));
    assert(!memcmp(backup,arena,200));
    /* Host stress for the bound, including short literal runs separated by
     * the least-profitable zero runs and fully arbitrary byte images. */
    for(unsigned trial=0;trial<500;trial++) {
        size_t n;
        random_data(&live,sizeof live);
        if(trial%3==0) for(size_t i=0;i<sizeof live;i+=3) {
            ((uint8_t *)&live)[i]=0; if(i+1<sizeof live) ((uint8_t *)&live)[i+1]=0;
        }
        assert(fm1_pattern_codec_encode((const uint8_t *)&live,sizeof live,encoded,sizeof encoded,&n)==FM1_CODEC_OK);
        assert(n<=sizeof live+(sizeof live+63u)/64u+12u);
    }
    /* Reservation holds despite worst-pattern outgoing edits after preparation. */
    assert(br_pattern_bank_init(&bank,arena,sizeof arena)==BR_BANK_OK);
    memset(&live,0,sizeof live);
    assert(br_pattern_bank_prepare(&bank,1,&live,&work,sizeof encoded)==BR_BANK_OK);
    random_data(&live,sizeof live); before=live;
    assert(br_pattern_bank_commit(&bank,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.active==1 && !bank.reserved);
    assert(br_pattern_bank_copy(&bank,0,&live,&clip)==BR_BANK_OK && !memcmp(&clip,&before,sizeof clip));
    /* Compressed clipboard lives in the same arena. If a replacement will
     * not fit, the old clipboard remains usable and every stored byte stays. */
    assert(br_pattern_bank_init(&bank,arena,200)==BR_BANK_OK);
    memset(&live,0,sizeof live); live.step[0][4]=123; before=live;
    assert(br_pattern_bank_clip_copy(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(br_pattern_bank_clip_paste(&bank,1,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.used==3 && bank.clip_length);
    old_size=bank.size; memcpy(backup,arena,200);
    random_data(&live,sizeof live);
    assert(br_pattern_bank_clip_copy(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_FULL);
    assert(bank.size==old_size && !memcmp(backup,arena,200));
    assert(br_pattern_bank_clip_paste(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&before,sizeof live));
    assert(br_pattern_bank_copy(&bank,1,&live,&clip)==BR_BANK_OK && !memcmp(&clip,&before,sizeof clip));
    /* Replacing the clipboard moves it behind an existing pattern; replacing
     * that earlier pattern must adjust the clipboard offset. */
    assert(br_pattern_bank_clip_copy(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(bank.clip_offset>bank.offset[1]);
    assert(br_pattern_bank_clip_paste(&bank,1,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    live.step[0][4]=777;
    assert(br_pattern_bank_clip_paste(&bank,0,&live,&work,encoded,sizeof encoded)==BR_BANK_OK);
    assert(!memcmp(&live,&before,sizeof live));
    shared_records();
    shared_stress();
    puts("pattern bank host experiment passed"); return 0;
}
