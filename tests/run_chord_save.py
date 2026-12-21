#!/usr/bin/env python3
"""SAVE keeps chord notes through the real SAVE button and a cold start (tests/test_chord_save.c); never touches hardware."""
import argparse, subprocess
from app_profile import app_flags
import host_target
host_target.activate(host_target.target(), with_poly=True)   # the product the suite selects; polyphony on, the device default
from run_drive import FLAGS, ROOT

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--reuse-dsp', action='store_true', help='accepted for the suite runner; DSP objects are never rebuilt here')
ap.parse_args()
objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objects:
    raise SystemExit('No host DSP objects; run tools/build_braids_host.sh with the product defines first')
out = ROOT / 'build/chord-save-test'
out.mkdir(parents=True, exist_ok=True)
binary = out / 'test_chord_save'
flags = app_flags(FLAGS, default='instrument')
subprocess.run(['c++', '-x', 'c', *flags, '-DFM1_DEVELOPMENT_DIAGNOSTICS=0', 'tests/test_chord_save.c',
                'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none', *map(str, objects), '-o', str(binary)], cwd=ROOT, check=True)
subprocess.run([str(binary)], cwd=ROOT, check=True)
