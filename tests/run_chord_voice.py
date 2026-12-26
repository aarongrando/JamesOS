#!/usr/bin/env python3
"""Chord voice: a chord step's second note plays on an extra voice while the sequencer runs (tests/test_chord_voice.c).
Built and run twice (tests/app_profile.py): with the instrument settings, where all tracks share one delay, and with the
historical ones, a delay per track; never touches hardware."""
import argparse, subprocess
from app_profile import app_profiles
import host_target
host_target.activate(host_target.target(), with_poly=True)   # the product the suite selects; polyphony on, the device default
from run_drive import FLAGS, ROOT

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--reuse-dsp', action='store_true', help='accepted for the suite runner; DSP objects are never rebuilt here')
ap.parse_args()
objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objects:
    raise SystemExit('No host DSP objects; run tools/build_braids_host.sh with the product defines first')
out = ROOT / 'build/chord-voice-test'
out.mkdir(parents=True, exist_ok=True)
for profile, flags in app_profiles(FLAGS):
    binary = out / f'test_chord_voice_{profile}'
    subprocess.run(['c++', '-x', 'c', *flags, '-DFM1_DEVELOPMENT_DIAGNOSTICS=0', 'tests/test_chord_voice.c',
                    'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none', *map(str, objects), '-o', str(binary)], cwd=ROOT, check=True)
    print(f'{profile} settings:', flush=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
