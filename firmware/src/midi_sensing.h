/* SPDX-License-Identifier: GPL-3.0-only */
/* MIDI Active Sensing (0xFE) on the MIDI in jack. MIDI cannot say that a cable was pulled or a sender
 * switched off, so the notes it held would sound until struck again. A sender that sends Active Sensing
 * sends something at least every 300 ms; once it has been seen, BR_MIDI_SENSING_MS with no byte at all means
 * the sender is gone, and every note held from MIDI is let go (br_midi_release_all). A sender that never
 * sends 0xFE is never timed out. Times in milliseconds (fm1_ms); the device checks in its jack poll (TIMER5),
 * only when no byte waits to be read, so a long stall of that poll is not taken for a silent wire. */
#ifndef BR_MIDI_SENSING_H
#define BR_MIDI_SENSING_H
#include <stdint.h>
#define BR_MIDI_SENSING_MS 330u                  /* 300 ms by the MIDI specification, and a margin */
typedef struct { volatile uint8_t on, lost; volatile uint32_t last; } br_midi_sensing_t;
/* A byte arrived at `now`; fe: it was Active Sensing. */
static inline void br_midi_sensing_rx(br_midi_sensing_t *s, uint32_t now, int fe)
{
    s->last = now;
    if (fe) s->on = 1u;
}
static inline void br_midi_sensing_check(br_midi_sensing_t *s, uint32_t now)
{
    if (s->on && (int32_t)(now - s->last) > (int32_t)BR_MIDI_SENSING_MS) { s->on = 0u; s->lost = 1u; }
}
/* 1 once after the sender was lost (the foreground then lets go of every MIDI note). */
static inline int br_midi_sensing_take(br_midi_sensing_t *s)
{
    if (!s->lost) return 0;
    s->lost = 0u;
    return 1;
}
#endif
