#!/usr/bin/env python3
"""Run the real-app cold-start stagger test on the host; never access hardware."""
import argparse
from pathlib import Path
import subprocess

from host_target import target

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
    out = ROOT / 'build/cold-stagger-test'
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not args.reuse_dsp:
            import os
            env = dict(os.environ)
            # The test is built at 44.1 kHz; the Plaits objects must use the same rate for the quiet windows to agree.
            env['PLAITS_CXXFLAGS'] = ' '.join([env.get('PLAITS_CXXFLAGS', ''), '-DFM1_NATIVE_OUTPUT_32K=0',
                                               '-DFM1_NATIVE_OUTPUT_48K=0'])
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT, env=env,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o'))
        objects += sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        if not objects:
            raise RuntimeError('No host DSP objects; run without --reuse-dsp')
        planner = out / 'planner.o'
        subprocess.run(['cc', *FLAGS, '-c', 'firmware/src/audio_fixed8_plan_unit.c',
                        '-o', str(planner)], cwd=ROOT, stdout=log,
                       stderr=subprocess.STDOUT, check=True)
        for paired in (0, 1):
            name = 'test_cold_stagger' if not paired else 'test_cold_pair'
            binary = out / name
            flags = ['-DBR_MODEL_MOD=1', f'-DBR_EXPECT_COLD_PAIR={paired}']
            # Exercise the actual product default and the opposite setting.
            if paired != (target() == 'fm1'):
                flags.append(f'-DBR_COLD_SYNTH_PAIR={paired}')
            subprocess.run(['c++', '-x', 'c', *FLAGS, *flags, 'tests/test_cold_stagger.c',
                            '-x', 'none', str(planner), *map(str, objects),
                            '-o', str(binary)], cwd=ROOT, stdout=log,
                           stderr=subprocess.STDOUT, check=True)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
            (out / ('pair.log' if paired else 'result.log')).write_text(result.stdout + result.stderr)
            print(name, result.stdout + result.stderr, end='')
            result.check_returncode()

if __name__ == '__main__':
    main()
