#!/usr/bin/env python3
"""Compare reference and instrument SixOp builds, including a scaling cache hit probe.

Exercise both floating-point profiles. Retain artifacts on a mismatch.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import filecmp
import shutil, subprocess, tempfile
from run_six_op_shared_postprocess import COMMON, PROFILES, VARIANTS
ROOT = Path(__file__).resolve().parents[1]
sources = []
for sub in ('plaits', 'stmlib'):
    sources.extend(sorted((ROOT / 'firmware/plaits/upstream' / sub).rglob('*.cc')))
sources.append(ROOT / 'firmware/braids/upstream/braids/resources.cc')
fixtures = ['tests/test_six_op_shared_postprocess.cc',
            'tests/test_six_op_feedback_zero_state.cc',
            'tests/test_six_op_amplitude_cache.cc',
            'tests/test_six_op_feedback_alias.cc',
            'tests/test_six_op_scaling_reuse.cc']
base = Path(tempfile.mkdtemp(prefix='six-op-combined-'))
passed = False
try:
    for profile, options in PROFILES.items():
        outputs = {}
        for variant, enabled in [('reference', 0), ('instrument', 1), ('stats', 1)]:
            out = base / ('%s-%s' % (profile, variant)); out.mkdir()
            flags = COMMON + options + VARIANTS['all'] + [
                '-DFM1_PLAITS_SQUARE_SUM_TABLE=1',
                '-DFM1_SIX_OP_FEEDBACK_ZERO_DISPATCH=%d' % enabled,
                '-DFM1_SIX_OP_SCALING_REUSE=%d' % enabled]
            stats = variant == 'stats'
            if stats:
                flags.append('-DFM1_SIX_OP_SCALING_REUSE_TEST=1')

            def compile_one(item):
                i, src = item; obj = out / ('%03d.o' % i)
                subprocess.run(['c++', *flags, '-c', str(src), '-o', str(obj)], cwd=ROOT, check=True)
                return obj
            with ThreadPoolExecutor(max_workers=2) as pool:
                objects = list(pool.map(compile_one, enumerate(sources)))
            for fixture in fixtures:
                if stats and fixture not in ('tests/test_six_op_scaling_reuse.cc',
                                             'tests/test_six_op_shared_postprocess.cc'):
                    continue
                exe = out / Path(fixture).stem
                extra = ['tests/test_six_op_scaling_reuse_stats.cc'] if stats else []
                subprocess.run(['c++', *flags, fixture, *extra, *map(str, objects), '-o', str(exe)],
                               cwd=ROOT, check=True)
                result = out / (Path(fixture).stem + '.bin')
                with result.open('wb') as stream:
                    subprocess.run([str(exe)], cwd=ROOT, stdout=stream, check=True)
                if variant == 'reference':
                    outputs[fixture] = result
                elif not filecmp.cmp(outputs[fixture], result, shallow=False):
                    raise SystemExit(f'{profile} {variant} {fixture}: output or state differs')
                else:
                    print(f'{profile} {variant} {fixture}: output and state match', flush=True)
            if variant == 'instrument':
                exe = out / 'kernel'
                subprocess.run(['c++', *flags, 'tests/test_six_op_feedback_zero_kernel.cc',
                                *map(str, objects), '-o', str(exe)], cwd=ROOT, check=True)
                subprocess.run([str(exe)], cwd=ROOT, check=True)
    passed = True
finally:
    if passed: shutil.rmtree(base)
    else: print('Retained binaries and streams: %s' % base, flush=True)
