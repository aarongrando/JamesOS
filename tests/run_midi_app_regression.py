#!/usr/bin/env python3
"""MIDI routing and recording through the real app (tests/test_midi_app_regression.c), with the instrument
settings and with the historical ones (tests/app_profile.py); never touches hardware."""
import subprocess
from app_profile import app_profiles
import host_target
host_target.activate(host_target.target(), with_poly=True)   # every instrument build has polyphony
from run_bank import FLAGS, ROOT

out = ROOT / 'build/midi-app-regression'
out.mkdir(parents=True, exist_ok=True)
objs = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objs:
    raise RuntimeError('host DSP objects missing')
for profile, flags in app_profiles(FLAGS):
    planner, binary = out / f'planner-{profile}.o', out / f'test-{profile}'
    subprocess.run(['cc', *flags, '-c', 'firmware/src/audio_fixed8_plan_unit.c', '-o', str(planner)], cwd=ROOT, check=True)
    subprocess.run(['c++', '-x', 'c', *flags, 'tests/test_midi_app_regression.c', '-x', 'none', str(planner),
                    *map(str, objs), '-o', str(binary)], cwd=ROOT, check=True)
    print(f'{profile} settings:', flush=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
