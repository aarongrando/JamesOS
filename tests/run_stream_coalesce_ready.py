#!/usr/bin/env python3
"""Compare all master state, WOW line and stereo output with master stream coalescing (BR_FX_STREAM_COALESCE_READY) off and on.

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
    out = ROOT / 'build/stream-coalesce-ready-test'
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
        for split, enabled, handoff in ((1, 0, 0), (1, 1, 0), (0, 0, 0), (0, 1, 0), (0, 1, 1)):
            extra = ['-DBR_TEST_LAST_CHANNEL=1', '-DBR_FX_MASTER_CENTER_WOW_XIP=1', '-pthread'] if handoff else []
            binary = out / ('fixture-%d-%d-%d' % (split, enabled, handoff))
            subprocess.run(['c++', '-x', 'c', *FLAGS, *extra,
                            '-UBR_MASTER_SPLIT_CORES', '-DBR_MASTER_SPLIT_CORES=%d' % split,
                            '-DBR_FX_STREAM_COALESCE_READY=%d' % enabled,
                            'tests/test_stream_coalesce_ready.c', '-x', 'none', str(planner),
                            *map(str, objects), '-o', str(binary)], cwd=ROOT, stdout=log, stderr=subprocess.STDOUT, check=True)
            data.append(subprocess.check_output([str(binary)], cwd=ROOT))
    for ix, candidate in enumerate(data[1:], 1):
        if data[0] == candidate:
            continue
        a = out / 'reference.bin'; b = out / 'candidate.bin'
        a.write_bytes(data[0]); b.write_bytes(candidate)
        raise SystemExit('master output/state hash mismatch for variant %d in %s' % (ix, out))
    print('master stream coalescing: output, full state and WOW line match after every range')


if __name__ == '__main__':
    main()
