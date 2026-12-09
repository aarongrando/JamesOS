/* SPDX-License-Identifier: GPL-3.0-only */
/* The MIDI input ring is emptied only by the foreground's tick. USB MIDI is not answered while the ring
 * is short of room, and JCP and the update request arrive on that same endpoint: a foreground that has
 * stopped emptying the ring (audio halted after a fault, a pattern switch that cannot be claimed) would
 * end all control over USB as soon as a clock or a keyboard filled it.
 *
 * fm1_midi_in_stalled() is asked once per pass of the main loop, before the tick. A tick that runs leaves
 * room, so the ring found short on FM1_MIDI_IN_STALL_POLLS passes in a row, over FM1_MIDI_IN_STALL_MS or
 * more, is not being emptied. The caller then drops what waits, and notes and clock from USB are dropped
 * at the door until the tick runs again and releases the notes whose ends may have gone. SysEx never
 * waits in the ring. */
#ifndef FM1_MIDI_IN_STALL_H
#define FM1_MIDI_IN_STALL_H
#include <stdint.h>

#define FM1_MIDI_IN_STALL_POLLS 8u
#define FM1_MIDI_IN_STALL_MS 1000u

typedef struct { uint32_t since_ms, polls; } fm1_midi_in_stall_t;

static inline int fm1_midi_in_stalled(fm1_midi_in_stall_t *s, uint32_t free_places, uint32_t room, uint32_t now_ms)
{
    if (free_places >= room) { s->polls = 0u; return 0; }
    if (!s->polls) s->since_ms = now_ms;
    if (s->polls < FM1_MIDI_IN_STALL_POLLS) ++s->polls;
    if (s->polls < FM1_MIDI_IN_STALL_POLLS || (uint32_t)(now_ms - s->since_ms) < FM1_MIDI_IN_STALL_MS) return 0;
    s->polls = 0u;
    return 1;
}
#endif
