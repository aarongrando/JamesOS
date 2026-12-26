#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile product selection and exercise the real build resolver without hardware.

Check identity, layout, slot, packaging, unsafe overrides and recorded reference settings.
The compiler must agree with the resolver for both products.
"""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# These checks choose every define themselves: drop the defines tests/host_target.py adds to every
# compiler call for an SMK suite run (BR_HOST_CFLAGS), or they would be checked twice over.
os.environ.pop('BR_HOST_CFLAGS', None)
SMK = '-DBR_PRODUCT=BR_PRODUCT_ID_SMK37'
FAILED = []


def check(ok, what):
    print(('ok    ' if ok else 'FAIL  ') + what, flush=True)
    if not ok:
        FAILED.append(what)


def compile_header(defines, asserts=''):
    """compile a unit that includes product.h (twice) -> (ok, compiler output)"""
    with tempfile.TemporaryDirectory(prefix='product-h-') as tmp:
        src = Path(tmp) / 'unit.c'
        src.write_text('#include "firmware/product.h"\n#include "firmware/product.h"\n' + asserts + '\nint x;\n')
        r = subprocess.run(['cc', '-std=c11', '-fsyntax-only', '-Werror', '-I', str(ROOT), *defines, str(src)],
                           capture_output=True, text=True)
        return r.returncode == 0, r.stderr


def expect_values(defines, values):
    lines = [f'_Static_assert(({k}) == ({v}), "{k.replace(chr(34), chr(39))}");' for k, v in values.items()]
    ok, err = compile_header(defines, '\n'.join(lines))
    check(ok, f'product.h {" ".join(defines) or "(no define)"}: {", ".join(f"{k}={v}" for k, v in values.items())}'
          + ('' if ok else '\n' + err))


def expect_error(defines, message):
    ok, err = compile_header(defines)
    check(not ok and message in err, f'product.h {" ".join(defines)} stops the compile: "{message}"'
          + ('' if not ok and message in err else '\n' + err))


FM1_VALUES = {'BR_PRODUCT_FM1': 1, 'BR_PRODUCT_SMK37': 0, 'BR_PRODUCT_PLAY_KEYS': '27u', 'BR_PRODUCT_APP_SLOT': '0x8DFBCu',
              'BR_PRODUCT_APP_WINDOW_END': '0x93000u', 'BR_PRODUCT_SETTINGS_MAGIC': '0x59474E44u', 'BR_CAP_PADS': 0,
              'BR_CAP_FADERS': 0, 'BR_CAP_WHEELS': 0, 'BR_CAP_VELOCITY': 0, 'BR_CAP_DIN_MIDI': 1,
              'sizeof BR_PRODUCT_NAME': 5, 'sizeof BR_PRODUCT_LOADER_IDENTITY': len('ota-FM-1_904') + 1}
SMK_VALUES = {'BR_PRODUCT_FM1': 0, 'BR_PRODUCT_SMK37': 1, 'BR_PRODUCT_PLAY_KEYS': '37u', 'BR_PRODUCT_APP_SLOT': '0x97400u',
              'BR_PRODUCT_APP_WINDOW_END': '0x9D000u', 'BR_PRODUCT_SETTINGS_MAGIC': '0x4B534F4Au', 'BR_CAP_PADS': 1,
              'BR_CAP_FADERS': 1, 'BR_CAP_WHEELS': 1, 'BR_CAP_VELOCITY': 1, 'BR_CAP_DIN_MIDI': 0,
              'sizeof BR_PRODUCT_NAME': 11, 'sizeof BR_PRODUCT_LOADER_IDENTITY': len('ota-SMK-37 Pro_9260001') + 1}


def header_checks():
    expect_values([], FM1_VALUES)
    expect_values([SMK], SMK_VALUES)
    for product in ([], [SMK]):
        expect_error(product + ['-DBR_CAP_POLY=0'], 'the build without polyphony was removed')
    expect_error(['-DBR_PRODUCT=3'], 'unknown BR_PRODUCT')
    expect_error(['-DBR_CAP_PADS=1'], 'do not define BR_CAP_*')
    expect_error([SMK, '-DBR_CAP_DIN_MIDI=1'], 'do not define BR_CAP_*')
    expect_error(['-DBR_PRODUCT_SMK37=1'], 'select the product with -DBR_PRODUCT')


def build_py(*args):
    r = subprocess.run([sys.executable, 'tools/build.py', '--print-config', *args], cwd=ROOT,
                       capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr


def config(*args):
    rc, out, err = build_py(*args)
    if rc:
        check(False, f'build.py --print-config {" ".join(args)} resolves\n{err}')
        return None
    return json.loads(out)


def header_agrees(c, what):
    """compile product.h with the -D/-include flags build.py resolved -> its polyphony macros agree"""
    defines = [f for f in c['cflags'] if f.startswith('-DBR_')]
    size = 'poly_size_os_sources' in c['build_settings']
    ok, err = compile_header(defines, f'_Static_assert(BR_CAP_POLY == {int(c["polyphony"])}, "poly");\n'
                                      f'_Static_assert(BR_POLY_SIZE_CONSTRAINED == {int(size)}, "size");')
    check(ok, f'{what}: product.h with its cflags gives BR_CAP_POLY={int(c["polyphony"])}, '
              f'BR_POLY_SIZE_CONSTRAINED={int(size)} as build.py reports' + ('' if ok else '\n' + err))


def build_py_checks():
    for target, expected in (('fm1', 'FM-1_9673043'), ('smk37', 'SMK-37 Pro_9653043')):
        paired = config('--target', target, '--build-number', '3043')
        if paired:
            check(paired['identity'] == expected, f'{target}: shared build suffix uses product-specific identity')
    rc, _, _ = build_py('--build-number', '123')
    check(rc != 0, 'build numbers must have four digits')
    rc, _, _ = build_py('--build-number', '3043', '--product', 'FM-1_9263043')
    check(rc != 0, 'explicit product and build-number are mutually exclusive')
    c = config()
    if c:
        header_agrees(c, 'FM-1')
        check(c['target'] == 'fm1' and c['product_define'] == '-DBR_PRODUCT=BR_PRODUCT_ID_FM1' and
              c['identity'] == 'FM-1_9261389' and c['app_slot_hex'] == '0x8DFBC' and c['package_layout'] == 'fm1' and
              c['polyphony'] and c['output_dir'] == 'build/pattern-device-candidate' and c['link_ready'] and
              '-DBR_INSTRUMENT_BUILD=1' in c['cflags'],
              'build.py default target is fm1: FM-1 define, FM-1_9261389, slot 0x8DFBC, fm1 layout, the instrument '
              'build with polyphony, build/pattern-device-candidate')
    c = config('--target', 'smk37')
    if c:
        header_agrees(c, 'SMK-37 Pro')
        check(c['target'] == 'smk37' and c['product_define'] == SMK and c['identity'] == 'SMK-37 Pro_9650001' and
              c['app_slot_hex'] == '0x97400' and c['package_layout'] == 'smk37' and c['polyphony'] and
              '-DBR_INSTRUMENT_BUILD=1' in c['cflags'],
              'build.py --target smk37: SMK define, SMK-37 Pro_9650001, slot 0x97400, smk37 layout, the instrument '
              'build with polyphony')
    for target in ('fm1', 'smk37'):
        release = config('--target', target, '--build-number', '3045',
                         '--diagnostics', 'distribution', '--release', '1.0')
        if release:
            check(release['release'] == '1.0' and release['version'] == '1.0' and release['packaged'],
                  f'{target}: distribution configuration produces a versioned package')
    rc, out, err = build_py('--define', 'BR_SEQ_2X8=0')
    check(rc == 2 and 'this switch was removed from the source' in err and not out,
          'build.py rejects an obsolete switch instead of silently ignoring it')
    # instrument_fx.c rejects the old pipeline even when master streaming is disabled.
    for t in ('fm1', 'smk37'):
        for switch in ('BR_AUDIO_FUSION_ONLY_BUILD=0', 'BR_FX_FINISH_MASTER_STREAM=2'):
            rc, out, err = build_py('--target', t, '--define', switch)
            check(rc == 2 and switch.split('=')[0] in err and not out,
                  f'build.py --target {t}: refuses {switch} before compilation')
        c = config('--target', t, '--define', 'BR_AUDIO_FUSION_ONLY_BUILD',
                   '--define', 'BR_FX_FINISH_MASTER_STREAM=0')
        if c:
            check('-DBR_FX_FINISH_MASTER_STREAM=0' in c['cflags'],
                  f'build.py --target {t}: non-streaming fused master accepted')
    for target, bad in (('fm1', 'SMK-37 Pro_9260012'), ('smk37', 'FM-1_9262153'), ('fm1', 'FM-2_1'),
                        ('smk37', 'SMK-37_1'), (None, 'SMK-37 Pro_1')):
        args = (['--target', target] if target else []) + ['--product', bad]
        rc, out, err = build_py(*args)
        check(rc == 2 and '--product must be' in err and not out,
              f'build.py {" ".join(args)}: wrong-prefix identity refused')
    # Apply the known changes since WP0 to the original reference settings.
    # FM-1_9262153 was cut before polyphony: today's build adds the polyphony keys (allowed below).
    refs = (('fm1', ['--product', 'FM-1_9262153', '--ui-hd'], 'build-settings-fm1-2153.json',
             {'polyphony', 'poly_size_os_sources'}),
            ('smk37', ['--target', 'smk37', '--product', 'SMK-37 Pro_9260012'],
             'build-settings-smk37-9260012.json',
             {'ui_hd', 'poly_size_os_sources'}))   # JamesOS-K had no HD option; the unified build records ui_hd
    for name, args, ref, extra_ok in refs:
        c = config('--pattern-device-candidate', '--app-opt', 'Oz', '--diagnostics', 'distribution', *args)
        if not c:
            continue
        want = json.loads((ROOT / 'tests/baselines' / ref).read_text())
        want['per_source_optimization']['src/pattern_sha256.c'] = 'Oz'
        # Project delete is part of every instrument build since 29 Nov 2026; the reference builds lacked it.
        want['per_source_optimization'].update({'src/project_delete_gate.c': 'Oz', 'src/project_delete_protocol.c': 'Oz'})
        # The kit interface moved out of the Plaits package's directory (firmware/plaits is a submodule).
        want['per_source_optimization']['plaits_kit/plaits_kit_c_api.cc'] = want['per_source_optimization'].pop('plaits/plaits_kit_c_api.cc')
        # Plaits 1372e5c moved these six units back to the DSP optimization level.
        for unit in ('engine/string_engine', 'engine/particle_engine', 'engine/swarm_engine',
                     'engine2/chiptune_engine', 'engine2/wave_terrain_engine', 'speech/sam_speech_synth'):
            path = f'upstream/plaits/dsp/{unit}.cc'
            for field in ('allowlist', 'selected_sources'):
                want['plaits_cold_tu_os'][field].remove(path)
            want['per_source_optimization']['plaits/' + path] = 'O3'
        # LLVM 23.1.8: the rendering units are back at the DSP optimization level.
        for unit in ('engine/fm_engine', 'engine/chord_engine', 'engine/wavetable_engine',
                     'engine2/six_op_engine', 'engine2/string_machine_engine'):
            path = f'upstream/plaits/dsp/{unit}.cc'
            for field in ('allowlist', 'selected_sources'):
                want['plaits_cold_tu_os'][field].remove(path)
            want['per_source_optimization']['plaits/' + path] = 'O3'
        # Without a selected compiler --print-config reports the reference flags.
        tc = os.environ.get('JIELI_TOOLCHAIN')
        llvm = tc and (Path(tc) / 'PI32V2_LLVM').is_file()
        if llvm:
            want['toolchain'] = (Path(tc) / 'PI32V2_LLVM').read_text().strip()
            want['llvm_units'] = 'all'
            want['llvm_tu_flags'] = os.environ.get('FM1_LLVM_TU_FLAGS', '')
        if llvm:
            want['per_source_optimization']['plaits_kit/plaits_kit_c_api.cc'] = 'O2'
        want['dinghy_and_pattern_size_flags'] = (
            ['-mllvm', '-enable-machine-outliner=always', '-mllvm', '-outliner-benefit-threshold=10']
            if llvm else [])
        want['app_size_link_flags'] = ['--icf=safe'] if llvm else []
        got, pending = c['build_settings'], {p.split('.')[0] for p in c['build_settings_pending']}
        # Polyphony on both products compiles its size-constrained units at -Os; the reference predates it.
        for unit in got.get('poly_size_os_sources', ()):
            key = unit if unit in want['per_source_optimization'] else 'plaits/' + unit
            check(want['per_source_optimization'].get(key) == 'O3' and got['per_source_optimization'].get(key) == 'Os',
                  f'{name}: {key} is compiled for size with polyphony (reference: O3)')
            want['per_source_optimization'][key] = 'Os'
        same = [k for k in want if k in got and k not in pending and got[k] == want[k]]
        differ = [k for k in want if k in got and k not in pending and got[k] != want[k]]
        missing = [k for k in want if k not in got]
        check(got['product_identity'] == c['identity'] and got['requested_defines'] == [],
              f'{name}: product identity and requested compiler defines are recorded')
        check(got['app_version'] == c['version'] and got['compiler_flags'] == c['cflags'] and
              got['sdk_required_sha256'] == {key: pin['sha256'] for key, pin in c['sdk']['pin'].items()},
              f'{name}: version, compiler flags and SDK pins are recorded')
        extra = sorted(set(got) - set(want) - extra_ok -
                       {'product_identity', 'app_version', 'requested_defines', 'compiler_flags', 'sdk_required_sha256'})
        check(not differ and not missing and not extra,
              f'{name}: predicted build-settings.json matches adjusted {ref} on {len(same)} keys '
              f'(build-output keys not compared: {", ".join(sorted(pending))})'
              + (f'\n  differ {differ} missing {missing} extra {extra}' if differ or missing or extra else ''))
    c = config('--pattern-device-candidate', '--app-opt', 'Oz', '--diagnostics', 'distribution',
               '--build-number', '3045', '--define', 'BR_MODEL_MOD=1')
    if c:
        check(c['build_settings']['requested_defines'] == ['BR_MODEL_MOD=1'],
              'explicit build definitions are recorded for reproduction')


if __name__ == '__main__':
    sys.path.insert(0, str(ROOT / "tools"))
    from test_verified_compile import check_cache
    check_cache()
    from test_build_guards import check_guards
    check_guards()
    header_checks()
    build_py_checks()
    if FAILED:
        raise SystemExit(f'{len(FAILED)} product switch check(s) failed')
    print('product switch: product.h selection, capabilities and guards; build.py targets: passed')
