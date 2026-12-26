#!/usr/bin/env python3
"""Hash the Plaits drums and all 24 synth models as the firmware drives them (tests/test_drum_render_hash.cc).

    python3 tests/run_drum_render_hash.py [--print]

Covers the three drum engines called directly with the kit's trigger values and chunk sizes
(162 settings each, plus the kick's half-rate kit entry) and synth-track models 21-23 through
the C API (27 settings each), then all 24 synth models through the C API (27 settings each:
Voice::Render and every engine). The expected hashes were recorded from 279d1ae, except synth 8, 11
and 17 (DUAL WAVE, FORMANT, FILTER NOISE), re-recorded after the Plaits engine optimizations merged in
1f3900f changed them at rounding level (peak 1 LSB, RMS <= 0.06 LSB on the host). Recorded before the
unreachable unpatched-trigger code was compiled out; any change to these sounds fails here. --print shows the current hashes without checking them.

Re-recorded 29 Nov 2026 for the shipped rate. Until 9899184 this runner passed no rate and so hashed the
engines at the header's old default, 32 kHz, which no unit runs. That commit fixed the rate at 44.1 kHz and
all 31 hashes changed. The values below equal what 5b8f745 (the commit before it) renders when it is given
the device build's own flags, so they record no change of sound. The comments on single entries describe
changes made at the earlier rate.

Synth 0, 1, 6, 8, 9, 11, 13, 14, 16, 18 and 20 re-recorded 22 Dec 2026 for the faster Plaits voice and engines
(Plaits bc70b39). The same notes rendered with Plaits 2380316, which gives all 31 earlier values, differ by at most
1 LSB, RMS 0.07 LSB per model. The kit's engines and the other models are unchanged.

Synth 1, 6, 12, 14 and 16 re-recorded 26 Dec 2026 for Plaits aca766c. Compared
with a3cda75 at 44.1 kHz, all 648 synth settings differ by at most one 16-bit
step, with RMS at most 0.112 steps per setting. Every kit hash is unchanged.
"""
import argparse
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FLAGS = ['-std=c++14', '-O2', '-DTEST', '-ffp-contract=off', '-fno-exceptions', '-fno-rtti',
         '-fno-threadsafe-statics', '-Dstmlib=plaits_stmlib', '-Ifirmware/plaits', '-Ifirmware/src',
         '-Ifirmware/plaits/upstream', '-Ifirmware/braids/upstream']
BRAIDS_FLAGS = ['-std=c++14', '-O2', '-fwrapv', '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics',
                '-Ifirmware/braids/upstream', '-Ifirmware/braids']
EXPECTED = {
    'engine bass': '02f0d35528a891d6',
    'engine bass_rate2': 'cfb364b9a4576412',
    'engine snare': 'f31668e8ace809d8',
    'engine hat': 'f2064e1660296c49',
    'model 21': '49da3df8c1385651',
    'model 22': '585b5329fece36d0',
    'model 23': '43bddad9c820a7b1',
    'synth 0': '4b8e5f8ddc89f13a',
    'synth 1': 'a096dd23d9f1f42c',
    'synth 2': 'e86f7538a454bdc1',
    'synth 3': '903832246ab2efeb',
    'synth 4': 'e38f6d8839d69ac9',
    'synth 5': '9c0d829f2901d1ea',
    'synth 6': '19f8211d82494d39',
    'synth 7': '2a4eb4ec545720d8',
    'synth 8': '0fad8707d94610dc',
    'synth 9': '7acc2ee4277ab34b',
    'synth 10': 'e9e40d905c3c07e8',
    'synth 11': 'd57f68f7ad84982e',
    'synth 12': 'c74dbadd552b1595',  # exp/plaits-calfix: Additive smooths twice per 24-frame render
    'synth 13': '299474e1ab62143c',
    'synth 14': 'ac3d1b2dab7f25fb',
    'synth 15': 'e8b6cf5264112f47',
    'synth 16': 'b914f93867ed4f72',
    'synth 17': '9ad1577e3b112a06',
    'synth 18': 'bae6c611af1be0a7',
    'synth 19': '36cc8d4fd78a041b',
    'synth 20': 'bf00435d53e13742',
    'synth 21': '3963b87f80be7314',
    'synth 22': '8a7bbb931a045d1a',
    'synth 23': '2f13fcd16a95dcab',
}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--print', action='store_true', help='print the hashes without checking them')
    args = ap.parse_args()
    out = ROOT / 'build/drum-render-hash'
    out.mkdir(parents=True, exist_ok=True)
    sources = [ROOT / 'firmware/plaits/plaits_c_api.cc']
    for sub in ('plaits', 'stmlib'):
        sources += sorted((ROOT / 'firmware/plaits/upstream' / sub).rglob('*.cc'))

    # The packed Plaits wavetables are initialised from the Braids resource bank.
    sources.append(ROOT / 'firmware/braids/upstream/braids/resources.cc')

    def compile_one(src):
        obj = out / (str(src.relative_to(ROOT)).replace('/', '_') + '.o')
        flags = BRAIDS_FLAGS if 'braids' in src.parts else FLAGS
        subprocess.run(['c++', *flags, '-c', str(src), '-o', str(obj)], cwd=ROOT, check=True,
                       stderr=subprocess.DEVNULL if 'braids' in src.parts else None)
        return obj

    with ThreadPoolExecutor() as pool:
        objects = list(pool.map(compile_one, sources))
    binary = out / 'test_drum_render_hash'
    subprocess.run(['c++', *FLAGS, 'tests/test_drum_render_hash.cc', *map(str, objects), '-o', str(binary)],
                   cwd=ROOT, check=True, stderr=subprocess.DEVNULL)
    lines = subprocess.check_output([str(binary)], cwd=ROOT, text=True).splitlines()
    got = {' '.join(l.split()[:2]): l.split()[2] for l in lines}
    if args.print:
        print('\n'.join(lines))
        return 0
    bad = [k for k in sorted(set(EXPECTED) | set(got)) if EXPECTED.get(k) != got.get(k)]
    for k in bad:
        print(f'{k}: expected {EXPECTED.get(k)} got {got.get(k)}')
    if bad:
        print(f'FAIL: {len(bad)} of {len(EXPECTED)} Plaits render hashes differ')
        return 1
    print(f'PASS: all {len(EXPECTED)} Plaits render hashes match the recorded values (4 drum engine paths, 24 synth models)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
