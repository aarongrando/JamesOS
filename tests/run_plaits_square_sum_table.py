#!/usr/bin/env python3
"""Compare square-noise output/phases and full hi-hat state with table off/on.

Both variants compile all upstream TUs with consistent defines. Strict and
product-like floating-point host runs do not replace target assembly/timing.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import subprocess
import tempfile
from run_six_op_shared_postprocess import COMMON, PROFILES

ROOT = Path(__file__).resolve().parents[1]


def main():
    sources = []
    for sub in ('plaits', 'stmlib'):
        sources.extend(sorted((ROOT / 'firmware/plaits/upstream' / sub).rglob('*.cc')))
    sources.append(ROOT / 'firmware/braids/upstream/braids/resources.cc')
    fixture = ROOT / 'tests/test_plaits_square_sum_table.cc'
    base = Path(tempfile.mkdtemp(prefix='plaits-square-sum-'))
    passed = False
    try:
        for profile, options in PROFILES.items():
            # pi32v2 R3 emits two instructions for 0.33f * count - 1
            # (multiply, then add), even with the DSP's relaxed FP flags.
            # A host FMA changes two of the seven exact table values.
            # Model R3 rounding in both variants, including the engine TUs.
            options = ['-ffp-contract=off' if flag == '-ffp-contract=fast' else flag
                       for flag in options]
            results = []
            for enabled in (0, 1):
                out = base / ('%s-%d' % (profile, enabled)); out.mkdir()
                flags = COMMON + options + ['-DFM1_PLAITS_SQUARE_SUM_TABLE=%d' % enabled]
                def compile_one(item):
                    index, src = item
                    obj = out / ('%03d.o' % index)
                    subprocess.run(['c++', *flags, '-c', str(src), '-o', str(obj)], cwd=ROOT, check=True)
                    return obj
                with ThreadPoolExecutor(max_workers=2) as pool:
                    objects = list(pool.map(compile_one, enumerate(sources)))
                exe = out / 'fixture'
                subprocess.run(['c++', *flags, str(fixture), *map(str, objects), '-o', str(exe)], cwd=ROOT, check=True)
                stream = out / 'state.bin'
                with stream.open('wb') as f:
                    subprocess.run([str(exe)], stdout=f, cwd=ROOT, check=True)
                results.append(stream)
            if results[0].read_bytes() != results[1].read_bytes():
                raise SystemExit('%s: raw samples, phase, engine or RNG mismatch' % profile)
            print('%s: raw samples, square phases, full hi-hat state and RNG match' % profile, flush=True)
        passed = True
    finally:
        if passed:
            shutil.rmtree(base)
        else:
            print('Retained artifacts: %s' % base, flush=True)


if __name__ == '__main__':
    main()
