#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the 1.1 voice scheduler with product delay, clock, MODEL and fixed8 settings."""
import subprocess
from app_profile import instrument_flags
import host_target
host_target.activate(host_target.target(), with_poly=True)
from run_drive import FLAGS, ROOT

objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
if not objects:
    raise SystemExit('Host DSP objects are required')
flags = instrument_flags(FLAGS)
out = ROOT / 'build/chord-dispatch-test'
out.mkdir(parents=True, exist_ok=True)
exe = out / 'test'
subprocess.run(['c++', '-x', 'c', *flags,
                '-DFM1_DEVELOPMENT_DIAGNOSTICS=0', 'tests/test_chord_dispatch.c',
                'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none', *map(str, objects),
                '-o', str(exe)], cwd=ROOT, check=True)
subprocess.run([str(exe)], cwd=ROOT, check=True)
