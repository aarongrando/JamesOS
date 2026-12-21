#include "../firmware/src/instrument_midi_routes.h"
#include "../firmware/src/midi_in_stall.h"
#include <assert.h>
int main(void)
{
    br_midi_routes_t s = {0}; volatile uint8_t ch[7] = {1,2,3,4,5,6,7};
    for (unsigned i=0; i<7; ++i) assert(br_midi_route_targets(ch,i+1) == (1u<<i));
    assert(!br_midi_route_targets(ch,0) && !br_midi_route_targets(ch,17));
    assert(br_midi_route_on(&s,ch,4,50) == 8u);
    assert(br_midi_route_set(&s,ch,3,0)==8u && !br_midi_route_targets(ch,4));
    assert(!br_midi_route_off(&s,4,50,0u)); /* switching OFF retires the held note */
    assert(br_midi_route_set(&s,ch,3,4)==8u);
    assert(br_midi_route_on(&s,ch,4,50) == 8u);
    assert(br_midi_route_on(&s,ch,4,51) == 8u);
    assert(!br_midi_route_off(&s,4,50,0u)); /* older pitch must not release latest lane */
    assert(br_midi_route_off(&s,4,51,0u) == 8u);
    ch[0]=4; ch[4]=4;
    assert(br_midi_route_on(&s,ch,4,30) == (1u|8u|16u));
    assert(br_midi_route_set(&s,ch,0,16)==1u);
    assert(br_midi_route_off(&s,4,30,0u) == (8u|16u));
    assert(br_midi_route_on(&s,ch,4,31)==(8u|16u));
    assert(br_midi_route_set(&s,ch,3,9)==8u); /* kit panic purges both lanes */
    assert(!br_midi_route_off(&s,4,31,0u));
    assert(br_midi_route_on(&s,ch,9,55)==8u);
    assert(br_midi_route_held(&s,9,55)==8u);     /* still sounding: the caller ends it before the next strike */
    assert(br_midi_route_on(&s,ch,9,55)==8u);
    assert(br_midi_route_off(&s,9,55,0u)==8u);      /* the next note-off ends the new strike */
    assert(!br_midi_route_off(&s,9,55,0u));         /* the other one finds nothing */
    /* A note-off that never came does not leave the key stuck: every later press gets its note-off. */
    assert(br_midi_route_on(&s,ch,9,56)==8u);
    for (unsigned i=0;i<5;++i) { assert(br_midi_route_on(&s,ch,9,56)==8u); assert(br_midi_route_off(&s,9,56,0u)==8u); }
    assert(!br_midi_route_held(&s,9,56));
    assert(!br_midi_route_set(&s,ch,3,17));
    assert(br_midi_route_on(&s,ch,16,42)==1u);
    br_midi_route_invalidate(&s, 1u);
    assert(br_midi_route_on(&s,ch,16,42)==1u);
    assert(!br_midi_route_off(&s,16,42,0u)); /* pre-load off cannot end new hit */
    assert(br_midi_route_off(&s,16,42,0u)==1u);
    assert(br_midi_route_on(&s,ch,16,45)==1u);
    br_midi_route_find(&s,16,45)->targets |= 0x80u; /* routed to ARP */
    br_midi_route_invalidate(&s, 1u);
    assert(!br_midi_route_held(&s,16,45));
    assert(br_midi_route_on(&s,ch,16,45)==1u);
    assert(!br_midi_route_off(&s,16,45,0u));
    assert(br_midi_route_off(&s,16,45,0u)==1u);
    memset(&s, 0, sizeof s);
    for (unsigned i=0;i<BR_MIDI_ROUTE_NOTES;++i) assert(br_midi_route_on(&s,ch,16,i)==1u);
    assert(!br_midi_route_on(&s,ch,16,100)); /* fail closed if full */
    for (unsigned i=0;i<BR_MIDI_ROUTE_NOTES;++i) assert(br_midi_route_off(&s,16,i,0u)==1u);
    assert(br_midi_route_on(&s,ch,16,42)==1u);
    br_midi_route_invalidate(&s, 1u);
    br_midi_route_forget_all(&s);                /* input flushed: the old note-off is not waited for */
    assert(br_midi_route_on(&s,ch,16,42)==1u && br_midi_route_off(&s,16,42,0u)==1u);
    for (unsigned i = 0; i < BR_MIDI_ROUTE_NOTES; ++i) assert(br_midi_route_on(&s,ch,16,i) == 1u);
    br_midi_route_invalidate(&s, 1u);
    assert(br_midi_route_on(&s,ch,16,100) == 1u); /* a ledger of lost offs cannot starve new pitches */
    assert(br_midi_route_off(&s,16,100,0u) == 1u);
    br_midi_route_forget_all(&s);
    ch[1] = ch[3] = 16u;
    assert(br_midi_route_on(&s,ch,16,65) == (1u|2u|8u));
    br_midi_route_find(&s,16,65)->targets |= BR_MIDI_ARP_BIT;
    br_midi_route_invalidate(&s,1u);
    assert(br_midi_route_held(&s,16,65) == (BR_MIDI_ARP_BIT|2u|8u)); /* another synth still owns ARP */
    br_midi_route_invalidate(&s,2u);
    assert(br_midi_route_off(&s,16,65,0u) == 8u); /* no mark survives into a kit-only entry */
    {   /* Independent grace periods across the clock wrap, including a late scan. */
        br_midi_route_forget_all(&s);
        ch[1] = ch[3] = 0u;
        for (unsigned n = 60; n <= 62; ++n) assert(br_midi_route_on(&s,ch,16,n) == 1u);
        br_midi_route_invalidate(&s, 1u);
        for (unsigned n = 60; n <= 62; ++n) {
            assert(br_midi_route_on(&s,ch,16,n) == 1u);
            assert(!br_midi_route_off(&s,16,n,UINT32_MAX - 54u + (n - 60u)*18u));
        }
        assert(s.retry_at == UINT32_MAX - 6u);
        s.retry_base = s.retry_at; s.retry_at = 0u;
        assert(br_midi_retry_due(&s, br_midi_route_find(&s,16,60)->stale, 1u));
        assert(!br_midi_retry_due(&s, br_midi_route_find(&s,16,62)->stale, 1u));
        assert(!br_midi_retry_due(&s, br_midi_route_find(&s,16,61)->stale, 1u));
        assert(s.retry_at == 11u);
        s.retry_base = s.retry_at; s.retry_at = 0u;
        assert(br_midi_retry_due(&s, br_midi_route_find(&s,16,61)->stale, 270u));
        assert(br_midi_retry_due(&s, br_midi_route_find(&s,16,62)->stale, 270u));
        assert(!s.retry_at);
    }
    {   /* the input ring is not being emptied: found short of room on eight passes over a second */
        fm1_midi_in_stall_t st = {0, 0}; uint32_t t = 5000u, k;
        for (k = 0; k < 100u; ++k) assert(!fm1_midi_in_stalled(&st, 24u, 24u, t += 50u));   /* room: never */
        for (k = 0; k < 7u; ++k) assert(!fm1_midi_in_stalled(&st, 3u, 24u, t += 400u));     /* a second gone, too few passes */
        assert(!fm1_midi_in_stalled(&st, 40u, 24u, t += 1u));                               /* a tick emptied it */
        for (k = 0; k < 20u; ++k) assert(!fm1_midi_in_stalled(&st, 3u, 24u, t += 50u));     /* passes enough, 950 ms */
        assert(fm1_midi_in_stalled(&st, 3u, 24u, t += 50u));                                /* 1000 ms: stalled */
        assert(!fm1_midi_in_stalled(&st, 0u, 24u, t += 1u));                                /* counted afresh */
        st.polls = 0u; t = 0xFFFFFE00u;                                                     /* the millisecond count wraps */
        for (k = 0; k < 7u; ++k) assert(!fm1_midi_in_stalled(&st, 0u, 24u, t += 100u));
        for (k = 0; k < 3u; ++k) assert(!fm1_midi_in_stalled(&st, 0u, 24u, t += 100u));
        assert(fm1_midi_in_stalled(&st, 0u, 24u, t += 100u));
    }
    return 0;
}
