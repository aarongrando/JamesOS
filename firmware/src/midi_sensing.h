/* SPDX-License-Identifier: GPL-3.0-only */
/* MIDI Active Sensing (0xFE) on the MIDI in jack. MIDI cannot say that a cable was pulled or a sender
 * switched off, so the notes it held would sound until struck again. A sender that sends Active Sensing
 * sends something at least every 300 ms; once it has been seen, BR_MIDI_SENSING_MS with no byte at all means
 * the sender is gone, and the jack's held notes are let go. A sender that never
 * sends 0xFE is never timed out. Times in milliseconds (fm1_ms); the device checks in its jack poll (TIMER5),
 * only when no byte waits to be read, so a long stall of that poll is not taken for a silent wire. */
#ifndef BR_MIDI_SENSING_H
#define BR_MIDI_SENSING_H
#include <stdint.h>
#define BR_MIDI_SENSING_MS 330u                  /* 300 ms by the MIDI specification, and a margin */
typedef struct { uint8_t on; uint32_t last; } br_midi_sensing_t;
static inline int br_midi_sensing_lost(br_midi_sensing_t *s, uint32_t now)
{
    if (!s->on || now - s->last <= BR_MIDI_SENSING_MS) return 0;
    s->on = 0u;
    return 1;
}
#endif
