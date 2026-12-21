#!/usr/bin/env python3
"""Live recording hold slots: 16 keyed entries per synth track plus overflow (tests/test_record_hold_slots.c); never touches hardware."""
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
out = ROOT / 'build/record-hold-slots-test'
out.mkdir(parents=True, exist_ok=True)
binary = out / 'test_record_hold_slots'
flags = app_flags(FLAGS, default='instrument')
subprocess.run(['c++', '-x', 'c', *flags, '-DFM1_DEVELOPMENT_DIAGNOSTICS=0', 'tests/test_record_hold_slots.c',
                'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none', *map(str, objects), '-o', str(binary)], cwd=ROOT, check=True)
subprocess.run([str(binary)], cwd=ROOT, check=True)
