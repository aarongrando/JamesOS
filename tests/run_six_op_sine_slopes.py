#!/usr/bin/env python3
"""Exact FM sine slopes: strict/device-FP, full Voice state and PCM/RNG.
Fresh isolated objects, <=2 compiler workers; no target build/device access.

Phase Distortion (model 1) reads the same sine inside its own loop. With the device's relaxed float flags the host
compiler may regroup that multiply, differently with the table and without, so there alone its samples may be 1 LSB
apart. The strict build, the RNG and every other model stay exact.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import array, shutil, subprocess, tempfile
from run_six_op_shared_postprocess import COMMON, PROFILES, VARIANTS
ROOT = Path(__file__).resolve().parents[1]
sources = []
for sub in ('plaits', 'stmlib'):
    sources.extend(sorted((ROOT / 'firmware/plaits/upstream' / sub).rglob('*.cc')))
sources.append(ROOT / 'firmware/braids/upstream/braids/resources.cc')
fixtures = ['tests/test_plaits_sine_slopes_all_models.cc', 'tests/test_six_op_amplitude_cache.cc']
base = Path(tempfile.mkdtemp(prefix='six-op-sine-slopes-'))
passed = False
# The run order and call sizes of test_plaits_sine_slopes_all_models.cc.
MODELS = [*range(24), 3, 0]
SIZES = [12, 12, 12, 12, 1, 1, 5, 11, 6, 12, 3, 9]


def same_but_phase_distortion(ref, got):
    """Whether two all-models streams match, model 1 to within 1 LSB."""
    if len(ref) != len(got): return False
    at = 0
    for run, model in enumerate(MODELS):
        for block in range(160):
            end = at + 4 * SIZES[(block + run) % len(SIZES)]
            if ref[at:end] != got[at:end]:
                pairs = zip(array.array('h', ref[at:end]), array.array('h', got[at:end]))
                if model != 1 or any(abs(x - y) > 1 for x, y in pairs): return False
            if ref[end:end + 4] != got[end:end + 4]: return False
            at = end + 4
    return at == len(ref)


try:
    for profile, options in PROFILES.items():
        outputs = {}
        for variant, enabled, test in [('base', 0, 0), ('slope', 1, 0), ('state', 1, 1)]:
            out = base / ('%s-%s' % (profile, variant)); out.mkdir()
            flags = COMMON + options + VARIANTS['all'] + [
                '-DFM1_PLAITS_SQUARE_SUM_TABLE=1', '-DFM1_SIX_OP_FEEDBACK_ZERO_DISPATCH=1',
                '-DFM1_SIX_OP_SCALING_REUSE=1', '-DFM1_SIX_OP_SINE_SLOPE_TABLE=%d' % enabled]
            if test: flags += ['-DFM1_SIX_OP_SINE_SLOPE_TEST=1']
            def compile_one(item):
                i, src = item; obj = out / ('%03d.o' % i)
                subprocess.run(['c++', *flags, '-c', str(src), '-o', str(obj)], cwd=ROOT, check=True)
                return obj
            with ThreadPoolExecutor(max_workers=2) as pool:
                objects = list(pool.map(compile_one, enumerate(sources)))
            outputs[variant] = []
            for fixture in fixtures:
                exe = out / Path(fixture).stem
                subprocess.run(['c++', *flags, fixture, *map(str, objects), '-o', str(exe)], cwd=ROOT, check=True)
                result = out / (Path(fixture).stem + '.bin')
                with result.open('wb') as stream: subprocess.run([str(exe)], cwd=ROOT, stdout=stream, check=True)
                outputs[variant].append(result)
            if test:
                for fixture in ('tests/test_six_op_sine_slopes.cc', 'tests/test_plaits_sine_slopes_full_state.cc'):
                    exe = out / Path(fixture).stem
                    subprocess.run(['c++', *flags, fixture, *map(str, objects), '-o', str(exe)], cwd=ROOT, check=True)
                    subprocess.run([str(exe)], cwd=ROOT, check=True)
                    print('%s %s: exact' % (profile, fixture), flush=True)
        for fixture, ref, test, instrumented in zip(fixtures, outputs['base'], outputs['slope'], outputs['state']):
            relaxed = profile != 'strict' and fixture == fixtures[0]
            match = same_but_phase_distortion if relaxed else bytes.__eq__
            if not all(match(ref.read_bytes(), other.read_bytes()) for other in (test, instrumented)):
                raise SystemExit('%s %s: output or canonical state differs' % (profile, fixture))
            print('%s %s: output and state match' % (profile, fixture), flush=True)
    passed = True
finally:
    if passed: shutil.rmtree(base)
    else: print('Retained binaries and streams: %s' % base, flush=True)
