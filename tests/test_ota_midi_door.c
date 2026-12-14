/* SPDX-License-Identifier: GPL-3.0-only */
/* An update while a program sends MIDI to the unit over USB (host; the real USB MIDI receive code of usb.c and
 * the real ota_session_closed of platform.c, cut out by tests/run_ota_midi_door.py; never hardware).
 *
 * During the running firmware's update session nothing empties the MIDI ring. Before the fix, clock and notes
 * from a DAW filled it, ep1_take then held back every EP1 OUT packet, the updater's SysEx replies with them,
 * and the install failed with "stopped answering". Now the session closes the ring's door to USB notes and
 * clock, and after a session that returns the foreground is told to let go of MIDI-held notes. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MQ 64u
#define FELUCCA_OTA 0
#define MIDI_INPUT_TIMESTAMP(i) ((void)0)
#define MIDI_INPUT_GENERATION(i) ((void)0)
#define RING_PUBLISH() ((void)0)
static struct { uint8_t sx_on; uint32_t rx_bad; } usb;
static uint32_t midi_in_q[MQ];
static volatile uint32_t mi_w, mi_r;
static unsigned sysex_bytes;
static void sysex_byte(uint8_t b) { (void)b; ++sysex_bytes; }

#include "ota_midi_door_cut.h"   /* the door, midi_in_event, EP1_ROOM and ep1_take from usb.c */

static volatile uint32_t midi_in_overflow;
static unsigned irq_depth;
static uint32_t irq_save(void) { return irq_depth++; }
static void irq_restore(uint32_t old) { assert(irq_depth == old + 1u); irq_depth = old; }

/* One USB packet: the host sends 4-byte USB-MIDI events, up to 16 in a packet. */
static int send(const uint32_t *ev, unsigned n)
{
    uint8_t b[64]; unsigned i;
    for (i = 0; i < n; ++i) { b[4*i] = (uint8_t)ev[i]; b[4*i+1] = (uint8_t)(ev[i] >> 8); b[4*i+2] = (uint8_t)(ev[i] >> 16); b[4*i+3] = (uint8_t)(ev[i] >> 24); }
    return ep1_take(b, 4u * n);
}
static int clock(void) { uint32_t e = 0xFu | 0xF8u << 8; return send(&e, 1u); }
static int note(uint8_t on, uint8_t pitch) { uint32_t e = (on ? 9u : 8u) | (uint32_t)(on ? 0x90u : 0x80u) << 8 | (uint32_t)pitch << 16 | (uint32_t)(on ? 100u : 0u) << 24; return send(&e, 1u); }
static int reply(void)   /* an updater reply: F0 22 24 35 01 02 F7, three SysEx events in one packet */
{
    uint32_t e[3] = { 4u | 0xF0u << 8 | 0x22u << 16 | 0x24u << 24, 4u | 0x35u << 8 | 0x01u << 16 | 0x02u << 24, 5u | 0xF7u << 8 };
    return send(e, 3u);
}

/* What a DAW does during a session of 5 s: 48 clock pulses a second, a note now and then, and the updater's
 * replies between. Returns how many replies were refused. */
static unsigned stream(unsigned rounds)
{
    unsigned refused = 0u, r, k;
    for (r = 0; r < rounds; ++r) {
        for (k = 0; k < 4u; ++k) (void)clock();
        (void)note(1u, (uint8_t)(48u + r % 12u));
        (void)note(0u, (uint8_t)(48u + r % 12u));
        if (!reply()) ++refused;
    }
    return refused;
}

static int mode;            /* 0: the session as before the fix; 1: through ota_session_closed */
static unsigned refused, replies_before;
static void ota_session(void)
{
    replies_before = sysex_bytes;
    refused = stream(60u);
    if (mode) assert(midi_in_closed && mi_w == mi_r && irq_depth == 0u);
}

#include "ota_midi_door_session.h"   /* ota_session_closed from platform.c */

int main(void)
{
    /* Before the fix: the session with the ring left open. 41 waiting messages leave fewer than 24 of 64
     * places, and from then on every packet is held back, the replies too. */
    mode = 0; mi_w = mi_r = 0u; sysex_bytes = 0u;
    ota_session();
    assert(refused > 40u && mi_w - mi_r > MQ - EP1_ROOM);
    printf("without the door: %u of 60 replies held back, %u messages waiting\n", refused, (unsigned)(mi_w - mi_r));

    /* The fix: a ring already holding 50 messages when the session starts, and the same stream. */
    mode = 1; mi_r = 0u; mi_w = 50u; sysex_bytes = 0u; midi_in_overflow = 0u;
    ota_session_closed();
    assert(refused == 0u && sysex_bytes - replies_before == 60u * 7u);
    /* After a session that returns: the door is open, the ring empty, and the foreground lets go of
     * MIDI-held notes (their note-offs went with the dropped input). */
    assert(!midi_in_closed && mi_w == mi_r && midi_in_overflow == 1u && irq_depth == 0u);
    /* Notes and clock are taken again, and the ring's back-pressure is as before. */
    assert(clock() && note(1u, 60u) && mi_w - mi_r == 2u);
    { unsigned k; for (k = 0; k < 60u; ++k) (void)clock(); }
    assert(mi_w - mi_r == MQ - EP1_ROOM + 1u && !clock() && !reply());
    printf("with the door: 0 of 60 replies held back; after the session notes and clock are taken again\n");
    return 0;
}
