#!/usr/bin/env python3
"""Punch effects and the chord voices' delay lines (tests/test_punch_chord_voice.c): a punch effect stops no
voice unless it needs one's memory, and ECHO then takes one line through the voice load balancer. Built and
run twice: with the global delay (both products) and with a delay per track. Uses the existing host DSP
objects; never touches hardware."""
import argparse
import subprocess
import host_target
host_target.activate(host_target.target(), with_poly=True)
from run_drive import FLAGS, ROOT
ap = argparse.ArgumentParser()
ap.add_argument('--reuse-dsp', action='store_true')
ap.parse_args()
objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objects:
    raise SystemExit('No host DSP objects; run tools/build_braids_host.sh with the product defines first')
out = ROOT / 'build/punch-chord-voice-test'
out.mkdir(parents=True, exist_ok=True)
for global_delay in (1, 0):
    binary = out / f'test_punch_chord_voice_{global_delay}'
    subprocess.run(['c++', '-x', 'c', *FLAGS, f'-DBR_FX_GLOBAL_DELAY={global_delay}', '-DFM1_DEVELOPMENT_DIAGNOSTICS=0',
                    'tests/test_punch_chord_voice.c', 'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none',
                    *map(str, objects), '-o', str(binary)], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
