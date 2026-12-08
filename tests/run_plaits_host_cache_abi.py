#!/usr/bin/env python3
"""Compile real C API/Voice cache layouts and inspect matched/mixed relocatable links."""
from pathlib import Path
import argparse
import platform
import re
import subprocess
import sys
ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cache-float', choices=('0', '1'), default='1')
args = parser.parse_args()
OUT = ROOT / ('build/plaits-host-cache-abi-float' + args.cache_float)
OUT.mkdir(parents=True, exist_ok=True)
COMMON = ['-std=c++14', '-O2', '-DTEST', '-fno-exceptions', '-fno-rtti',
          '-fno-threadsafe-statics', '-fwrapv', '-Dstmlib=plaits_stmlib',
          '-Ifirmware/plaits', '-Ifirmware/src', '-Ifirmware/plaits/upstream',
          '-Ifirmware/braids/upstream', '-DPLAITS_INTERNAL_SAMPLE_RATE=44100',
          '-DFM1_PLAITS_SOURCE_RATE_32K=0', '-DFM1_PLAITS_SOURCE_RATE_44100=1',
          '-DFM1_PLAITS_SOURCE_RATE_38400=0', '-DFM1_PLAITS_SOURCE_RATE_48000=0',
          '-DFM1_PLAITS_SRC_LAGRANGE4=0', '-DFM1_PLAITS_SRC_FLOAT_PHASE_FRACTION=0',
          '-DFM1_PLAITS_PHASE_LUT=0', '-DFM1_NATIVE_OUTPUT_32K=0',
          '-DFM1_NATIVE_OUTPUT_48K=0', '-DFM1_PLAITS_WAVES_STACK_SCRATCH=0',
          '-DFM1_PLAITS_WAVES_BOOT_SCRATCH_BSS=1', '-DFM1_BRAIDS_PACK_WT_WAVES=0',
          '-DFM1_PLAITS_CACHE_FLOAT_CONTROLS=' + args.cache_float]
VARIANTS = [(0,0),(1,0),(0,1),(1,1)]
LOG = OUT / 'compile.log'
with LOG.open('w') as log:
    def run(cmd):
        log.write('+ ' + ' '.join(map(str,cmd)) + '\n'); log.flush()
        p = subprocess.run(cmd, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT)
        if p.returncode:
            log.flush(); print(LOG.read_text(), file=sys.stderr); raise SystemExit(p.returncode)
    for level, decay in VARIANTS:
        name = f'{level}{decay}'
        flags = COMMON + [f'-DFM1_PLAITS_VOICE_LEVEL_CACHE={level}', f'-DFM1_PLAITS_VOICE_DECAY_CACHE={decay}']
        for kind, src in [('api','firmware/plaits/plaits_c_api.cc'),
                          ('voice','firmware/plaits/upstream/plaits/dsp/voice.cc'),
                          ('caller','tests/test_plaits_host_cache_abi.cc')]:
            run(['c++', *flags, '-c', src, '-o', str(OUT / f'{kind}-{name}.o')])
    for api in ('00','10','01','11'):
        for voice in ('00','10','01','11'):
            linked = OUT / f'link-caller{api}-api{api}-voice{voice}.o'
            run(['c++','-r','-nostdlib',str(OUT / f'caller-{api}.o'),str(OUT / f'api-{api}.o'),str(OUT / f'voice-{voice}.o'),'-o',str(linked)])
            syms = subprocess.check_output(['nm','-u',str(linked)], text=True)
            unresolved = [line for line in syms.splitlines() if re.search(r'plaits_state_abi_',line)]
            if bool(unresolved) != (api != voice):
                raise SystemExit(f'FAIL api={api} voice={voice}: unresolved ABI symbols {unresolved}; artifacts: {OUT}')
    # Mismatch caller and API while keeping API and Voice matched. Size/layout
    # guard must also detect a host caller compiled with stale cache capacity.
    for caller, api in [('00','10'),('10','01'),('11','00'),('00','11')]:
        linked = OUT / f'link-caller{caller}-api{api}-voice{api}.o'
        run(['c++','-r','-nostdlib',str(OUT / f'caller-{caller}.o'),str(OUT / f'api-{api}.o'),str(OUT / f'voice-{api}.o'),'-o',str(linked)])
        syms = subprocess.check_output(['nm','-u',str(linked)], text=True)
        if not any('plaits_state_abi_' in line for line in syms.splitlines()):
            raise SystemExit(f'FAIL caller={caller} api={api}: stale ABI not detected; artifacts: {OUT}')
    # A final link must succeed with matching objects and reject both kinds
    # of mismatch. Dead stripping discards unrelated DSP implementations.
    for caller, api, voice, expected in [('11','11','11',True), ('00','11','11',False), ('11','11','01',False)]:
        exe = OUT / f'final-caller{caller}-api{api}-voice{voice}'
        linker = '-Wl,-dead_strip' if platform.system() == 'Darwin' else '-Wl,--gc-sections'
        cmd = ['c++',linker,str(OUT / f'caller-{caller}.o'),str(OUT / f'api-{api}.o'),str(OUT / f'voice-{voice}.o'),'-o',str(exe)]
        result = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
        (OUT / f'final-{caller}-{api}-{voice}.log').write_text(result.stdout + result.stderr)
        if (result.returncode == 0) != expected or (not expected and 'plaits_state_abi_' not in result.stderr):
            raise SystemExit(f'FAIL final link caller={caller} api={api} voice={voice}: {result.stderr}; artifacts: {OUT}')
print(f'PASS float-cache={args.cache_float}: 4 real C API capacity checks, 4 matched and 16 mismatched relocatable links; positive and negative final links')
