/* MIDI routing helpers. Channels are 1..16, with 0 meaning OFF; destination bits 0..2 are synths,
 * bits 3..6 are the four kit lanes. The bounded note ledger ensures an old
 * note-off follows its original destinations across a routing change. */
#ifndef BR_INSTRUMENT_MIDI_ROUTES_H
#define BR_INSTRUMENT_MIDI_ROUTES_H
#include <stdint.h>
#include <string.h>
#define BR_MIDI_DESTINATIONS 7u
#define BR_MIDI_ROUTE_NOTES 64u
#define BR_MIDI_DRUM_BITS 0x78u
#define BR_MIDI_ARP_BIT 0x80u
/* On the input queue only: data byte one's unused high bit identifies the jack.
 * The USB parser rejects this bit. In the ledger it travels with the channel,
 * never with the pitch or the MPE expression channel. */
#define BR_MIDI_JACK_BIT 0x80u
#define BR_MIDI_JACK_LOST 0xFEu
#define BR_MIDI_OFF_GRACE_MS 48u
enum { BR_MIDI_NEW, BR_MIDI_OWED, BR_MIDI_AMBIGUOUS = 128u };
_Static_assert(BR_MIDI_OFF_GRACE_MS + 1u < BR_MIDI_AMBIGUOUS, "retry deadline fits in seven bits");

typedef struct { uint8_t channel, note, targets, stale; } br_midi_route_note_t;
typedef struct {
    br_midi_route_note_t note[BR_MIDI_ROUTE_NOTES];
    uint8_t drum_channel[4], drum_note[4], drum_active;
    uint8_t release_cursor, release_match, release_mask;
    uint32_t retry_at, retry_base;
} br_midi_routes_t;

static inline uint8_t br_midi_route_targets(const volatile uint8_t channels[7], uint8_t channel)
{
    uint8_t bits = 0u; uint32_t i;
    if (!channels || channel < 1u || channel > 16u) return 0u;
    for (i = 0; i < BR_MIDI_DESTINATIONS; ++i)
        if (channels[i] == channel) bits |= (uint8_t)(1u << i);
    return bits;
}
static inline br_midi_route_note_t *br_midi_route_find(br_midi_routes_t *s, uint8_t ch, uint8_t note)
{
    uint32_t i;
    for (i = 0; i < BR_MIDI_ROUTE_NOTES; ++i)
        if (s->note[i].channel == ch && s->note[i].note == note) return &s->note[i];
    return 0;
}
/* The destinations on which this note still sounds from an earlier strike (the top bit of the targets is
 * the caller's own mark). A note-on for such a note ends that strike first. */
static inline uint8_t br_midi_route_held(br_midi_routes_t *s, uint8_t ch, uint8_t note)
{
    br_midi_route_note_t *e = s ? br_midi_route_find(s, ch, note) : 0;
    return e ? e->targets : 0u;
}
/* Remember the owner and original destinations. One pass finds an existing
 * strike or a spare slot. Reuse a retired entry only when no empty one remains.
 * Refuse a note if every slot is live, as we could not release it. */
static inline br_midi_route_note_t *br_midi_route_start(br_midi_routes_t *s, uint8_t ch, uint8_t note,
                                                        uint8_t targets, uint8_t *earlier)
{
    br_midi_route_note_t *e = 0;
    uint32_t i;
    if (!s || !targets || note > 127u) return 0;
    for (i = 0; i < BR_MIDI_ROUTE_NOTES; ++i) {
        br_midi_route_note_t *r = &s->note[i];
        if (r->channel == ch && r->note == note) { e = r; break; }
        if (!r->channel || (!e && !r->targets)) e = r;
    }
    if (!e) return 0;
    *earlier = e->targets;
    e->stale = i < BR_MIDI_ROUTE_NOTES && !e->targets ? BR_MIDI_OWED : BR_MIDI_NEW;
    e->channel = ch; e->note = note;
    e->targets = targets;
    for (i = 0; i < 4u; ++i) if (targets & (1u << (i + 3u))) {
        s->drum_channel[i] = ch; s->drum_note[i] = note;
        s->drum_active |= (uint8_t)(1u << i);
    }
    return e;
}
static inline uint8_t br_midi_route_on(br_midi_routes_t *s, const volatile uint8_t channels[7], uint8_t ch, uint8_t note)
{
    uint8_t earlier;
    br_midi_route_note_t *e = br_midi_route_start(s, ch, note, br_midi_route_targets(channels, ch & 127u), &earlier);
    return e ? e->targets : 0u;
}
static inline uint8_t br_midi_route_off(br_midi_routes_t *s, uint8_t ch, uint8_t note, uint32_t now)
{
    br_midi_route_note_t *e; uint8_t targets; uint32_t i;
    if (!s || !ch || note > 127u) return 0u;
    e = br_midi_route_find(s, ch, note);
    if (!e) return 0u;
    if (e->stale == BR_MIDI_OWED && e->targets) {
        /* MIDI carries no generation ID. Wait briefly for a second off, then let the
         * sole off count. New strikes and explicit panics supersede this fallback. */
        uint32_t due = (now + BR_MIDI_OFF_GRACE_MS) | 1u;
        e->stale = (uint8_t)(BR_MIDI_AMBIGUOUS | due);
        if (!s->retry_at) s->retry_at = due;
        return 0u;
    }
    targets = e->targets;
    for (i = 0; i < 4u; ++i) if (targets & (1u << (i + 3u))) {
        if (!(s->drum_active & (1u << i)) || s->drum_channel[i] != ch || s->drum_note[i] != note)
            targets &= (uint8_t)~(1u << (i + 3u));
        else s->drum_active &= (uint8_t)~(1u << i);
    }
    memset(e, 0, sizeof *e);
    return targets;
}
/* The caller scans the earliest due batch before admitting new messages.
 * All other deadlines are within one grace period of that first deadline.
 * Recover their full timestamps from the low seven bits, even if the
 * foreground ran late or the millisecond clock wrapped during the scan. */
static inline int br_midi_retry_due(br_midi_routes_t *s, uint8_t stale, uint32_t now)
{
    if (!(stale & BR_MIDI_AMBIGUOUS)) return 0;
    uint32_t due = s->retry_base + ((stale - s->retry_base) & 127u);
    if ((int32_t)(now - due) >= 0) return 1;
    if (!s->retry_at || (int32_t)(due - s->retry_at) < 0) s->retry_at = due;
    return 0;
}
/* Invalidate all outstanding routes for stopped parts before a session load,
 * panic or other bulk reassignment. Keep note tombstones for later offs. */
static inline void br_midi_route_invalidate(br_midi_routes_t *s, uint8_t parts)
{
    uint8_t purge = (uint8_t)(parts & 7u); uint32_t i;
    if (!s) return;
    if (parts & 8u) { purge |= BR_MIDI_DRUM_BITS; s->drum_active = 0u; }
    for (i = 0; i < BR_MIDI_ROUTE_NOTES; ++i) {
        uint8_t targets = s->note[i].targets & (uint8_t)~purge;
        if (!(targets & 7u)) targets &= (uint8_t)~BR_MIDI_ARP_BIT;
        s->note[i].targets = targets;
    }
}
/* The input was flushed and note-offs may be lost with it: no entry may wait for one. Call after the
 * parts have been stopped. */
static inline void br_midi_route_forget_all(br_midi_routes_t *s)
{
    if (s) memset(s, 0, sizeof *s);
}
/* Change one destination. Return affected part-mask: bit 0..2 synth, bit 3
 * kit. Caller must immediately stop/cancel those parts and their record holds.
 * The kit engine currently only has a whole-part panic, so all kit ownership
 * is invalidated. Outstanding input keys remain tombstones until their offs. */
static inline uint8_t br_midi_route_set(br_midi_routes_t *s, volatile uint8_t channels[7], uint32_t dest, uint8_t channel)
{
    uint8_t parts;
    if (!s || !channels || dest >= 7u || channel > 16u || channels[dest] == channel) return 0u;
    parts = dest < 3u ? (uint8_t)(1u << dest) : 8u;
    br_midi_route_invalidate(s, parts);
    channels[dest] = channel;
    return parts;
}
#endif
