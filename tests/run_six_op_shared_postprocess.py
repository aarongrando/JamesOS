#!/usr/bin/env python3
"""Differential test both channels and RNG across Voice optimizations.

Compares the reference with the combined instrument selectors. Run explicitly:
  python3 tests/run_six_op_shared_postprocess.py
Uses the host build's strict flags and the installed device's DSP FP/optimization
flags with its source-rate selectors. These are host builds: FM1_DEVICE is not
defined because its sections and CPU instructions require the JieLi toolchain.
Target code generation, timing and sound need separate validation.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
COMMON = ['-std=c++14', '-DTEST', '-fno-exceptions', '-fno-rtti',
          '-fno-threadsafe-statics', '-fwrapv', '-Dstmlib=plaits_stmlib',
          '-Ifirmware/plaits', '-Ifirmware/src', '-Ifirmware/plaits/upstream',
          '-Ifirmware/braids/upstream', '-DPLAITS_INTERNAL_SAMPLE_RATE=44100',
          '-DFM1_PLAITS_SOURCE_RATE_32K=0', '-DFM1_PLAITS_SOURCE_RATE_44100=1',
          '-DFM1_PLAITS_SOURCE_RATE_38400=0', '-DFM1_PLAITS_SOURCE_RATE_48000=0',
          '-DFM1_PLAITS_SRC_LAGRANGE4=0', '-DFM1_PLAITS_SRC_FLOAT_PHASE_FRACTION=0',
          '-DFM1_PLAITS_PHASE_LUT=0', '-DFM1_NATIVE_OUTPUT_32K=0',
          '-DFM1_NATIVE_OUTPUT_48K=0', '-DFM1_PLAITS_WAVES_STACK_SCRATCH=0',
          '-DFM1_PLAITS_WAVES_BOOT_SCRATCH_BSS=1', '-DFM1_BRAIDS_PACK_WT_WAVES=0']
PROFILES = {
    'strict': ['-O2', '-ffp-contract=off'],
    'device-fp-host': ['-O3', '-fno-fast-math', '-fno-builtin',
                       '-ffp-contract=fast', '-fno-signed-zeros',
                       '-fno-trapping-math', '-fassociative-math'],
}
VARIANTS = {
    'reference': [],
    'all': ['-DFM1_PLAITS_SIX_OP_SHARE_POSTPROCESS=1',
            '-DFM1_PLAITS_VOICE_LEVEL_CACHE=1',
            '-DFM1_PLAITS_VOICE_DECAY_CACHE=1'],
}


def main():
    sources = []
    for sub in ('plaits', 'stmlib'):
        sources.extend(sorted((ROOT / 'firmware/plaits/upstream' / sub).rglob('*.cc')))
    # The real resource TU supplies the Braids wave initializer if a future
    # configuration enables it; the installed profile selects unpacked waves.
    sources.append(ROOT / 'firmware/braids/upstream/braids/resources.cc')
    voice = ROOT / 'firmware/plaits/upstream/plaits/dsp/voice.cc'
    sources.remove(voice)
    fixture = ROOT / 'tests/test_six_op_shared_postprocess.cc'
    with tempfile.TemporaryDirectory(prefix='six-op-postprocess-') as temp:
        base = Path(temp)
        for profile, options in PROFILES.items():
          # Fixed is the installed wrapper; unfixed exercises live patch decay
          # and direct Voice API behavior. No Voice layout varies within one
          # executable: both voice.cc and fixture receive the same selectors.
          for fixed in (1, 0):
            out = base / ('%s-fixed%d' % (profile, fixed))
            out.mkdir()
            flags = COMMON + options + ['-DFM1_PLAITS_CAPI_FIXED_PATCH=%d' % fixed]
            def compile_one(item):
                index, src = item
                obj = out / ('%03d.o' % index)
                subprocess.run(['c++', *flags, '-c', str(src), '-o', str(obj)],
                               cwd=ROOT, check=True)
                return obj
            with ThreadPoolExecutor(max_workers=2) as pool:
                objects = list(pool.map(compile_one, enumerate(sources)))
            reference = None
            for name, selectors in VARIANTS.items():
                variant_flags = flags + selectors
                obj = out / ('voice-%s.o' % name)
                subprocess.run(['c++', *variant_flags,
                                '-c', str(voice), '-o', str(obj)], cwd=ROOT, check=True)
                exe = out / ('fixture-%s' % name)
                subprocess.run(['c++', *variant_flags, str(fixture), str(obj),
                                *map(str, objects), '-o', str(exe)], cwd=ROOT, check=True)
                output = subprocess.check_output([str(exe)], cwd=ROOT)
                if reference is None:
                    reference = output
                elif output != reference:
                    raise SystemExit('%s fixed=%d %s: output or RNG mismatch' %
                                     (profile, fixed, name))
            print('%s fixed=%d: identical both-channel output and RNG' % (profile, fixed))


if __name__ == '__main__':
    main()
