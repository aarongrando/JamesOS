#!/usr/bin/env python3
"""Voice memory by need (tests/test_chord_voice_big.c): SPEECH, PARTICLES and STRING play on 16 KB chord
voices, each the whole of a delay line with its header in a piece of voices 0 and 1, and so does a track with
MODEL modulation, whose notes each keep the engine they started on. Built with MODEL modulation and run twice: with
the global delay (both products) and with a delay per track. Uses the existing host DSP objects; never touches
hardware."""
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
out = ROOT / 'build/chord-voice-big-test'
out.mkdir(parents=True, exist_ok=True)
for global_delay in (1, 0):
    binary = out / f'test_chord_voice_big_{global_delay}'
    subprocess.run(['c++', '-x', 'c', *FLAGS, f'-DBR_FX_GLOBAL_DELAY={global_delay}', '-DBR_MODEL_MOD=1', '-DFM1_DEVELOPMENT_DIAGNOSTICS=0',
                    'tests/test_chord_voice_big.c', 'firmware/src/audio_fixed8_plan_unit.c', '-x', 'none',
                    *map(str, objects), '-o', str(binary)], cwd=ROOT, check=True)
    subprocess.run([str(binary)], cwd=ROOT, check=True)
