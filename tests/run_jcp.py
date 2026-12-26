#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise JCP frames, parameter edits, steps and transport in the host app.

    python3 tests/run_suite.py --config fm1 --only run_jcp --baseline none
    python3 tests/run_suite.py --config smk37 --only run_jcp --baseline none
"""
import argparse
from pathlib import Path
import subprocess
import host_target
from run_reader import FLAGS            # the same build flags as the reader test

ROOT = Path(__file__).resolve().parents[1]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--reuse-dsp', action='store_true')
    args = ap.parse_args()
    out = ROOT / 'build/jcp-test' / host_target.target()
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not args.reuse_dsp:
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o'))
        objects += sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        if not objects:
            raise RuntimeError('No host DSP objects; run without --reuse-dsp')
        planner = out / 'planner.o'
        subprocess.run(['cc', *FLAGS, '-c', 'firmware/src/audio_fixed8_plan_unit.c', '-o', str(planner)],
                       cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        binary = out / 'test_jcp'
        subprocess.run(['c++', '-x', 'c', *FLAGS, 'tests/test_jcp.c', '-x', 'none', str(planner),
                        *map(str, objects), '-o', str(binary)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
    result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
    (out / 'result.log').write_text(result.stdout + result.stderr)
    print(result.stdout + result.stderr, end='')
    result.check_returncode()


if __name__ == '__main__':
    main()
