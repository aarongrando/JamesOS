#!/usr/bin/env python3
"""Compare all master state, WOW line and stereo output with the centered-ladder skip off and on.

Uses existing host DSP objects via --reuse-dsp when they are compatible. No
firmware build or device access. Run in the single host-build stream.
"""
import argparse
from pathlib import Path
import subprocess
from run_master_ladder_equiv import FLAGS

ROOT = Path(__file__).resolve().parents[1]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--reuse-dsp', action='store_true')
    args = ap.parse_args()
    out = ROOT / 'build/master-skip-center-ladder-test'
    out.mkdir(parents=True, exist_ok=True)
    with (out / 'compile.log').open('w') as log:
        if not args.reuse_dsp:
            subprocess.run(['sh', 'tools/build_braids_host.sh'], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        objects = sorted((ROOT / 'build/host/braids').glob('*.o')) + sorted((ROOT / 'build/host/plaits_reference').glob('*.o'))
        if not objects:
            raise RuntimeError('No host DSP objects')
        planner = out / 'planner.o'
        subprocess.run(['cc', *FLAGS, '-c', 'firmware/src/audio_fixed8_plan_unit.c', '-o', str(planner)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
        data = []
        for enabled in (0, 1):
            binary = out / ('fixture-%d' % enabled)
            subprocess.run(['c++', '-x', 'c', *FLAGS,
                            '-DBR_FX_MASTER_SKIP_CENTER_LADDER=%d' % enabled,
                            'tests/test_master_skip_center_ladder.c', '-x', 'none', str(planner),
                            *map(str, objects), '-o', str(binary)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
            data.append(subprocess.check_output([str(binary)], cwd=ROOT))
    if data[0] != data[1]:
        a = out / 'reference.bin'; b = out / 'candidate.bin'
        a.write_bytes(data[0]); b.write_bytes(data[1])
        raise SystemExit('master output/state hash mismatch; streams retained in %s' % out)
    print('master centered ladder call skip: output, full state and WOW line match after every range')


if __name__ == '__main__':
    main()
