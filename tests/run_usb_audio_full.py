#!/usr/bin/env python3
"""USB AUDIO = MASTER / FULL on the host; never accesses hardware.

Two programs from tests/test_usb_audio_full.c:
  path  the actual block commit from firmware/src/platform.c and the actual USB tap from
        firmware/src/usb.c, with app_audio's request to CPU1 as firmware/src/dinghy.c writes it:
        the level recorded with MASTER and with FULL at several knob positions, the setting or the
        recording changing between blocks and inside one, the 48 kHz path, no recording;
  codec the offline project codec keeps the setting's bit;
  app   the setting on TEMPO, knob 4, and its bit in the saved project."""
from pathlib import Path
import argparse
import re
import subprocess
import tempfile
from run_bank import FLAGS

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--reuse-dsp', action='store_true', help='accepted for the suite; the host objects are reused')
ap.parse_args()
ROOT = Path(__file__).resolve().parents[1]
platform = (ROOT / 'firmware/src/platform.c').read_text()
usb = (ROOT / 'firmware/src/usb.c').read_text()
dinghy = (ROOT / 'firmware/src/dinghy.c').read_text()


def region(text, first, last, include_last=False):
    start = text.index(first)
    end = text.index(last, start)
    return text[start:end + (len(last) if include_last else 0)] + '\n'


request = re.findall(r'^\s*br_fx_output_scale_request = (.+?);', dinghy, re.M)
assert len(request) == 1, request          # one writer: app_audio, before the effects finish
with tempfile.TemporaryDirectory(prefix='fm1-usb-audio-full-') as tmp:
    tmp = Path(tmp)
    (tmp / 'usb_audio_full_usb_state.inc').write_text(region(usb, '#define UA_N 1024u', '} rs;\n#endif\n', True))
    (tmp / 'usb_audio_full_switch.inc').write_text(
        region(platform, '/* USB AUDIO = MASTER / FULL', 'static volatile uint8_t fm1_usb_audio_full;') +
        'static volatile uint8_t fm1_usb_audio_full;\n#endif\n')
    (tmp / 'usb_audio_full_usb_tap.inc').write_text(
        region(usb, '/* platform_audio_block_done is the sole tap caller.', '/* the next packet into d'))
    (tmp / 'usb_audio_full_commit.inc').write_text(
        region(platform, '/* USB AUDIO = FULL while a computer records', '/* Audio load counters in crystal ticks') +
        '#define BR_OUTPUT_SCALE_REQUEST (' + request[0] + ')\n')
    for opt in ('-O0', '-O2'):
        exe = tmp / ('path' + opt)
        subprocess.run(['cc', '-std=c11', opt, '-fwrapv', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                        '-Wno-unused-variable', '-DUSB_FULL_PATH=1', '-I', str(tmp), '-I', str(ROOT / 'firmware/src'),
                        '-I', str(ROOT / 'firmware/gen'), str(ROOT / 'tests/test_usb_audio_full.c'), '-o', str(exe)],
                       cwd=ROOT, check=True)
        subprocess.run([str(exe)], cwd=ROOT, check=True)
    subprocess.run(['cc', '-std=c11', '-O0', '-Wno-unused-function', '-DUSB_FULL_CODEC=1', '-I', str(ROOT / 'firmware/src'),
                    str(ROOT / 'tests/test_usb_audio_full.c'), '-o', str(tmp / 'codec')], cwd=ROOT, check=True)
    subprocess.run([str(tmp / 'codec')], cwd=ROOT, check=True)

out = ROOT / 'build/usb-audio-full'
out.mkdir(parents=True, exist_ok=True)
objs = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objs:
    raise RuntimeError('host DSP objects missing')
subprocess.run(['cc', *FLAGS, '-c', 'firmware/src/audio_fixed8_plan_unit.c', '-o', str(out / 'planner.o')], cwd=ROOT, check=True)
subprocess.run(['c++', '-x', 'c', *FLAGS, 'tests/test_usb_audio_full.c', '-x', 'none', str(out / 'planner.o'),
                *map(str, objs), '-o', str(out / 'test')], cwd=ROOT, check=True)
subprocess.run([str(out / 'test')], cwd=ROOT, check=True)
