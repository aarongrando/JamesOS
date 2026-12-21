#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An update while a program sends MIDI to the unit over USB: the update session closes the MIDI ring's door.

    python3 tests/run_ota_midi_door.py

Cuts the real code out of the firmware (usb.c: the door, midi_in_event, EP1_ROOM and ep1_take; platform.c:
ota_session_closed) and runs tests/test_ota_midi_door.c over it on the host. Never touches hardware. The
code is the same on both products, so it is built once.
"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def cut(text, start, end, name):
    i = text.find(start)
    if i < 0:
        sys.exit(f'ota midi door: {name}: start not found: {start!r}')
    j = text.find(end, i)
    if j < 0:
        sys.exit(f'ota midi door: {name}: end not found: {end!r}')
    return text[i:j]


def main():
    usb = (ROOT / 'firmware/src/usb.c').read_text()
    sysex = cut(usb, 'static uint8_t sx_frame[', '#define SXQ', 'SysEx buffer')
    sysex += cut(usb, 'static void sysex_byte(', '/* one USB-MIDI event', 'SysEx assembly')
    sysex += cut(usb, 'static int ota_frame_get(', '\n#endif', 'SysEx read')
    usb = usb[usb.index('static volatile uint32_t mi_w, mi_r, mo_w, mo_r;'):]
    platform = (ROOT / 'firmware/src/platform.c').read_text()
    door = cut(usb, '#ifndef FELUCCA_LOADER\n', 'static void midi_out_event', 'door')   # the door's flags and
    if 'midi_in_closed' not in door:                                                  # MIDI_IN_RING_OPEN
        sys.exit('ota midi door: usb.c has no midi_in_closed door')
    event = cut(usb, 'static void midi_in_event(uint32_t pkt)', '/* one EP1 OUT packet', 'midi_in_event')
    take = cut(usb, '#define EP1_ROOM', 'static void ep1_rx(void)', 'ep1_take')
    session = cut(platform, 'static void ota_session_closed(void)', '\n}\n', 'ota_session_closed') + '\n}\n'
    stall = cut(platform, '    {   /* the ring is not being emptied:', '\n#endif', 'stall detector')
    jcp = (ROOT / 'firmware/src/instrument_jcp.h').read_text()
    ping = cut(jcp, 'static uint32_t jcp_pack7(', 'static void jcp_w32(', 'JCP codec')
    ping += cut(jcp, 'static int br_jcp_frame(', '\n#endif', 'JCP receive')
    with tempfile.TemporaryDirectory(prefix='ota-midi-door-') as tmp:
        t = Path(tmp)
        (t / 'ota_sysex.h').write_text(sysex)
        (t / 'ota_stall.h').write_text(stall)
        (t / 'ota_jcp.h').write_text(ping)
        (t / 'ota_midi_door_cut.h').write_text(door + event + take)
        (t / 'ota_midi_door_session.h').write_text(session)
        exe = t / 'test_ota_midi_door'
        r = subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                            '-I', tmp, str(ROOT / 'tests/test_ota_midi_door.c'), '-o', str(exe)],
                           capture_output=True, text=True)
        if r.returncode:
            print(r.stdout + r.stderr)
            print('ota midi door: build failed')
            return 1
        r = subprocess.run([str(exe)], capture_output=True, text=True)
        print(r.stdout + r.stderr, end='')
        if r.returncode:
            print('ota midi door: FAIL')
            return 1
    print('PASS: an update session refuses USB notes and clock at the door; the updater\'s replies get through')
    return 0


if __name__ == '__main__':
    sys.exit(main())
