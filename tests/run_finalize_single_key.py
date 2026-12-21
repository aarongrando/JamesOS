#!/usr/bin/env python3
"""Compare four-way kit finalizers, wide/compact scratch and one/two FX workers.

Only the fusion-only build (BR_AUDIO_FUSION_ONLY_BUILD=1, what both products are) is run. With the
switch off, br_audio_source_graph_layout is compiled to refuse every graph, so a joined partial
frame cannot be accepted there and this fixture has nothing to compare."""
import argparse
from pathlib import Path
import platform
import subprocess

ROOT = Path(__file__).resolve().parents[1]
FLAGS = [
    '-std=gnu11', '-O2', '-fwrapv', '-pthread', '-ffunction-sections', '-fdata-sections',
    '-DBR_AUDIO_INTERNAL_BLOCK160=0', '-DBR_AUDIO_INTERNAL_BLOCK256=1',
    '-DFM1_NATIVE_OUTPUT_32K=0', '-DFM1_NATIVE_OUTPUT_48K=0',
    '-DPLAITS_INTERNAL_SAMPLE_RATE=44100', '-DFM1_PLAITS_SOURCE_RATE_32K=0',
    '-DFM1_PLAITS_SOURCE_RATE_44100=1', '-DFM1_PLAITS_SOURCE_RATE_38400=0',
    '-DFM1_PLAITS_SOURCE_RATE_48000=0', '-DFM1_PLAITS_SRC_LAGRANGE4=0',
    '-DFM1_PLAITS_SRC_FLOAT_PHASE_FRACTION=0', '-DFM1_PLAITS_PHASE_LUT=0',
    '-DBR_FX_RATE_SIGNED_441_RECIP=0', '-DBR_FX_TAPE_WOW_DELTA_LUT=0',
    '-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=0', '-DBR_AUDIO_FAILURE_JOB_PROFILE_DIAG=0',
    '-DBR_AUDIO_FAILURE_JOB_STAGE_PROFILE_DIAG=0',
]
INCLUDES = [f'-Ifirmware/{p}' for p in
            ('src', 'gen', 'plaits', 'plaits/upstream', 'braids', 'braids/upstream')]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reuse-dsp', action='store_true',
                        help='Reuse existing host DSP objects when their sources are unchanged')
    args = parser.parse_args()
    out = ROOT / 'build/finalize-single-key-test'
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not args.reuse_dsp:
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT,
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o'))
        objects += sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        if not objects:
            raise RuntimeError('No host DSP objects; run without --reuse-dsp')
        planner = out / 'planner.o'
        subprocess.run(['cc', *FLAGS, *INCLUDES, '-c', 'firmware/src/audio_fixed8_plan_unit.c',
                        '-o', str(planner)], cwd=ROOT, stdout=log,
                       stderr=subprocess.STDOUT, check=True)
        linker = '-Wl,-dead_strip' if platform.system() == 'Darwin' else '-Wl,--gc-sections'
        # Isolate the finalizer change from the storage change.
        variants = ((0, 0), (1, 0), (1, 1))
        for fusion_only in (1,):
            config = [f'-DBR_AUDIO_FUSION_ONLY_BUILD={fusion_only}']
            for value, compact in variants:
                subprocess.run(['c++', '-x', 'c', *FLAGS, *INCLUDES, *config,
                                f'-DBR_AUDIO_KIT_FINALIZE_SINGLE_KEY={value}',
                                f'-DBR_AUDIO_COMPACT_SCRATCH={compact}',
                                'tests/test_partial_frame_reconstruction.c', '-x', 'none',
                                str(planner), *map(str, objects), linker,
                                '-o', str(out / f'test_{fusion_only}_{value}_{compact}')], cwd=ROOT,
                               stdout=log, stderr=subprocess.STDOUT, check=True)
    for fusion_only in (1,):
        for kit in (76,):
            for lane in range(4):
                for pattern in (0, 1):
                    for poison in (0, 1):
                        case = [str(kit), str(lane), str(pattern), str(poison)]
                        outputs = []
                        for value, compact in variants:
                            result = subprocess.run([str(out / f'test_{fusion_only}_{value}_{compact}'), *case],
                                                    cwd=ROOT, capture_output=True)
                            if result.returncode:
                                raise SystemExit(f'fusion={fusion_only}, candidate={value}, compact={compact}, case={case} failed:\n'
                                                 + result.stderr.decode(errors='replace'))
                            outputs.append(result.stdout)
                        if any(o != outputs[0] for o in outputs[1:]):
                            raise SystemExit(f'single-key differential mismatch: fusion={fusion_only} case={case}')
                    print(f'PASS fusion={fusion_only} kit={kit} lane={lane} pattern={pattern}, clean and poisoned')
    reference = subprocess.check_output([str(out / 'test_1_1_0'), 'serial'])
    for mode in ('serial', 'parallel'):
        if subprocess.check_output([str(out / 'test_1_1_1'), mode]) != reference:
            raise SystemExit(f'FX scratch mismatch in {mode} mode')
    print('PASS wide serial vs compact serial and parallel FX with rotating worker roles')
    print('single-key finalizer: PCM/key reference and baseline/candidate frames match')


if __name__ == '__main__':
    main()
