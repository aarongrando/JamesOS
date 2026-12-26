#!/usr/bin/env python3
"""Run the real-app arpeggiator test on the host, with the instrument settings and with the
historical ones (tests/app_profile.py); never access hardware."""
import argparse
from app_profile import app_profiles
import host_target
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
FLAGS = [
    '-std=c11', '-O2', '-fwrapv', '-Wno-unused-function',
    '-DFM1_NATIVE_OUTPUT_32K=0', '-DFM1_NATIVE_OUTPUT_48K=0',
    '-DBR_AUDIO_INTERNAL_BLOCK160=0', '-DBR_AUDIO_INTERNAL_BLOCK256=1',
    '-DPLAITS_INTERNAL_SAMPLE_RATE=44100', '-DFM1_PLAITS_SOURCE_RATE_32K=0',
    '-DFM1_PLAITS_SOURCE_RATE_44100=1', '-DFM1_PLAITS_SOURCE_RATE_38400=0',
    '-DFM1_PLAITS_SOURCE_RATE_48000=0', '-DFM1_PLAITS_SRC_LAGRANGE4=0',
    '-DFM1_PLAITS_SRC_FLOAT_PHASE_FRACTION=0', '-DFM1_PLAITS_PHASE_LUT=0',
    '-DBR_FX_RATE_SIGNED_441_RECIP=0', '-DBR_FX_TAPE_WOW_DELTA_LUT=0',
    '-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=0', '-Ifirmware/src', '-Ifirmware/gen',
]

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--reuse-dsp', action='store_true',
                    help='Use existing host objects only when their C++ sources/headers are unchanged')
    args = ap.parse_args()
    host_target.activate(host_target.target(), with_poly=True)   # every instrument build has polyphony
    out = ROOT / 'build/arp-test'
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not args.reuse_dsp:
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o'))
        objects += sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        if not objects:
            raise RuntimeError('No host DSP objects; run without --reuse-dsp')
        binaries = []
        for profile, flags in app_profiles(FLAGS):
            planner = out / f'planner-{profile}.o'
            subprocess.run(['cc', *flags, '-c', 'firmware/src/audio_fixed8_plan_unit.c',
                            '-o', str(planner)], cwd=ROOT, stdout=log,
                           stderr=subprocess.STDOUT, check=True)
            binary = out / f'test_arp_{profile}'
            subprocess.run(['c++', '-x', 'c', *flags, 'tests/test_arp.c',
                            '-x', 'none', str(planner), *map(str, objects),
                            '-o', str(binary)], cwd=ROOT, stdout=log,
                           stderr=subprocess.STDOUT, check=True)
            binaries.append((profile, binary))
    for profile, binary in binaries:
        print(f'{profile} settings:', flush=True)
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
        (out / f'result-{profile}.log').write_text(result.stdout + result.stderr)
        print(result.stdout + result.stderr, end='')
        result.check_returncode()

if __name__ == '__main__':
    main()
