#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The product switch itself (firmware/product.h, tools/build.py --target), host only, builds nothing.

product.h: FM-1 is the default; -DBR_PRODUCT selects SMK-37 Pro (by name or number); the data
macros and capabilities of each product. Polyphony (BR_CAP_POLY) is a capability of both
products (product.h: SMK-37 default on, FM-1 default off: tools/build.py turns it on for FM-1
device candidates with -DBR_CAP_POLY=1); BR_POLY_SCHEDULER follows
it (either spelling selects it). BR_POLY_SUPPORT = BR_CAP_POLY || BR_PRODUCT_SMK37;
BR_POLY_SIZE_CONSTRAINED (and a non-empty BR_POLY_COLD) for both instruments. Still
stopped: an unknown product, a hardware BR_CAP_* or BR_PRODUCT_FM1/SMK37 on the command line,
BR_CAP_POLY not 0/1, BR_CAP_POLY and BR_POLY_SCHEDULER disagreeing, and a
command-line BR_POLY_SUPPORT, BR_POLY_SIZE_CONSTRAINED or BR_POLY_COLD.

build.py --print-config: each target resolves to its product define, identity, slot, layout and
paths; the WP0 reference build commands predict the reference build-settings.json
(tests/baselines/build-settings-*.json), adjusted for project transfer, deletion, Plaits
and LLVM size options, on every key that does not depend on the build output
(FM-1: the reference was cut before polyphony, so its polyphony keys and the one unit polyphony
compiles for size are allowed for);
a wrong-prefix identity is refused. Interface: HD (-DBR_UI_HD=1, "ui_hd": true, plain output
directories without an -hd suffix) is the only interface of both targets; --ui-hd resolves exactly as the default; the
standard interface was removed, so --ui-standard is refused, as is --ui-hd with --ui-standard.
Polyphony: FM-1 device candidates default to
polyphony: -DBR_CAP_POLY=1, the size-constrained configuration (poly_size_os_sources), the plain
output directory, "polyphony": true; --polyphony resolves exactly as the default; --no-polyphony
(the build without polyphony, retired on 29 Nov 2026) is refused for both targets. The cflags of every resolved
configuration, compiled against product.h, give the BR_CAP_POLY / BR_POLY_SIZE_CONSTRAINED that
build.py reports.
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


def expect_values(defines, values, undefined=()):
    lines = [f'_Static_assert(({k}) == ({v}), "{k.replace(chr(34), chr(39))}");' for k, v in values.items()]
    lines += [f'#ifdef {k}\n#error "{k} defined"\n#endif' for k in undefined]
    ok, err = compile_header(defines, COLD_PRELUDE + '\n'.join(lines))
    check(ok, f'product.h {" ".join(defines) or "(no define)"}: {", ".join(f"{k}={v}" for k, v in values.items())}'
          + (f'; {", ".join(undefined)} undefined' if undefined else '') + ('' if ok else '\n' + err))


def expect_error(defines, message):
    ok, err = compile_header(defines)
    check(not ok and message in err, f'product.h {" ".join(defines)} stops the compile: "{message}"'
          + ('' if not ok and message in err else '\n' + err))


FM1_VALUES = {'BR_PRODUCT_FM1': 1, 'BR_PRODUCT_SMK37': 0, 'BR_PRODUCT_PLAY_KEYS': '27u', 'BR_PRODUCT_APP_SLOT': '0x8DFBCu',
              'BR_PRODUCT_APP_WINDOW_END': '0x93000u', 'BR_PRODUCT_SETTINGS_MAGIC': '0x59474E44u', 'BR_CAP_PADS': 0,
              'BR_CAP_FADERS': 0, 'BR_CAP_WHEELS': 0, 'BR_CAP_VELOCITY': 0, 'BR_CAP_DIN_MIDI': 1,
              'BR_CAP_POLY': 1, 'BR_POLY_SCHEDULER': 1, 'BR_POLY_SUPPORT': 1,
              'BR_POLY_SIZE_CONSTRAINED': 1,
              'sizeof BR_PRODUCT_NAME': 5, 'sizeof BR_PRODUCT_LOADER_IDENTITY': len('ota-FM-1_904') + 1}
SMK_VALUES = {'BR_PRODUCT_FM1': 0, 'BR_PRODUCT_SMK37': 1, 'BR_PRODUCT_PLAY_KEYS': '37u', 'BR_PRODUCT_APP_SLOT': '0x97400u',
              'BR_PRODUCT_APP_WINDOW_END': '0x9D000u', 'BR_PRODUCT_SETTINGS_MAGIC': '0x4B534F4Au', 'BR_CAP_PADS': 1,
              'BR_CAP_FADERS': 1, 'BR_CAP_WHEELS': 1, 'BR_CAP_VELOCITY': 1, 'BR_CAP_DIN_MIDI': 0,
              'BR_POLY_SUPPORT': 1, 'BR_POLY_SIZE_CONSTRAINED': 1,
              'sizeof BR_PRODUCT_NAME': 11, 'sizeof BR_PRODUCT_LOADER_IDENTITY': len('ota-SMK-37 Pro_9260001') + 1}
# FM-1 with polyphony: the engine switch, the support code and the size-constrained mode
FM1_POLY = {'BR_PRODUCT_FM1': 1, 'BR_CAP_POLY': 1, 'BR_POLY_SCHEDULER': 1, 'BR_POLY_SUPPORT': 1,
            'BR_POLY_SIZE_CONSTRAINED': 1, 'BR_CAP_DIN_MIDI': 1, 'BR_CAP_PADS': 0}
# BR_POLY_COLD is empty (stringises to "") except in the size-constrained configuration
COLD_SET = {'sizeof COLD_STR(BR_POLY_COLD) > 1': 1}
COLD_PRELUDE = '#define COLD_STR_(...) #__VA_ARGS__\n#define COLD_STR(x) COLD_STR_(x)\n'


def header_checks():
    # Polyphony is part of every build (the build without it was removed on 29 Nov 2026): product.h fixes
    # BR_CAP_POLY, BR_POLY_SCHEDULER and BR_POLY_SUPPORT at 1; both products use the same size profile.
    expect_values([], dict(FM1_VALUES, **COLD_SET))
    expect_values(['-DBR_PRODUCT=BR_PRODUCT_ID_FM1'], FM1_VALUES)
    expect_values(['-DBR_PRODUCT=1'], {'BR_PRODUCT_FM1': 1})
    expect_values(['-DBR_INSTRUMENT_BUILD=1'], {'FM1_SIX_OP_PACK_BANKS': 1})
    expect_values([SMK, '-DBR_INSTRUMENT_BUILD=1'], {'FM1_SIX_OP_PACK_BANKS': 1})
    expect_values([SMK, '-DBR_INSTRUMENT_BUILD=1', '-DFM1_SIX_OP_PACK_BANKS=0'], {'FM1_SIX_OP_PACK_BANKS': 0})
    expect_values(['-DBR_INSTRUMENT_BUILD=1', '-DFM1_SIX_OP_PACK_BANKS=0'], {'FM1_SIX_OP_PACK_BANKS': 0})
    # asking for polyphony, by either name, is accepted and changes nothing
    expect_values(['-DBR_CAP_POLY=1'], dict(FM1_POLY, **COLD_SET))
    expect_values(['-DBR_PRODUCT=BR_PRODUCT_ID_FM1', '-DBR_CAP_POLY=1'], FM1_POLY)
    expect_values(['-DBR_POLY_SCHEDULER=1'], FM1_POLY)        # old -D spelling
    expect_values(['-DBR_CAP_POLY=1', '-DBR_POLY_SCHEDULER=1'], FM1_POLY)
    # SMK-37 uses the same size profile
    expect_values([SMK], dict(SMK_VALUES, BR_CAP_POLY=1, BR_POLY_SCHEDULER=1, **COLD_SET))
    expect_values(['-DBR_PRODUCT=2'], {'BR_PRODUCT_SMK37': 1, 'BR_CAP_POLY': 1})
    expect_values([SMK, '-DBR_CAP_POLY=1'], {'BR_CAP_POLY': 1, 'BR_POLY_SCHEDULER': 1,
                                             'BR_POLY_SUPPORT': 1, 'BR_POLY_SIZE_CONSTRAINED': 1})
    expect_values([SMK, '-DBR_POLY_SCHEDULER=1'], {'BR_CAP_POLY': 1})   # old -D spelling
    # a build without polyphony is refused, for both products and by either name
    for prod in ([], [SMK]):
        for off in (['-DBR_CAP_POLY=0'], ['-DBR_POLY_SCHEDULER=0'], ['-DBR_CAP_POLY=0', '-DBR_POLY_SCHEDULER=1'],
                    ['-DBR_CAP_POLY=1', '-DBR_POLY_SCHEDULER=0'], ['-DBR_CAP_POLY=2']):
            expect_error(prod + off, 'the build without polyphony was removed')
        for v in ('0', '1'):
            expect_error(prod + [f'-DBR_POLY_SUPPORT={v}'], 'BR_POLY_SUPPORT is fixed at 1')
            expect_error(prod + [f'-DBR_POLY_SIZE_CONSTRAINED={v}'], 'do not define them')
        expect_error(prod + ['-DBR_POLY_COLD='], 'do not define them')
    # unknown product
    for bad in ('-DBR_PRODUCT=3', '-DBR_PRODUCT=0', '-DBR_PRODUCT=BR_PRODUCT_ID_SMK38'):
        expect_error([bad], 'unknown BR_PRODUCT')
    # hardware capabilities and product flags are not command-line options
    for cap in ('PADS', 'FADERS', 'WHEELS', 'VELOCITY', 'DIN_MIDI', 'SUPPLY396'):
        for v in ('0', '1'):
            expect_error([f'-DBR_CAP_{cap}={v}'], 'do not define BR_CAP_*')
    # the screen reader is part of every build (its switch was removed, Dec 2026)
    for prod in ([], [SMK]):
        for v in ('0', '1'):
            expect_error(prod + [f'-DBR_CAP_READER={v}'], 'do not define BR_CAP_READER')
    expect_error([SMK, '-DBR_CAP_DIN_MIDI=1'], 'do not define BR_CAP_*')
    for flag in ('-DBR_PRODUCT_FM1=1', '-DBR_PRODUCT_SMK37=1', '-DBR_PRODUCT_SMK37=0'):
        expect_error([flag], 'select the product with -DBR_PRODUCT')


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


CAND = ('--pattern-device-candidate', '--app-opt', 'Oz')


def poly_checks():
    """polyphony is a build option of both products (device candidates only)"""
    # The instrument build is the default mode: a plain invocation resolves as with the old candidate options.
    for extra in ((), ('--diagnostics', 'distribution')):
        c, d = config('--target', 'fm1', *extra), config('--target', 'fm1', *CAND, *extra)
        if c and d:
            check(c == d, f'build.py --target fm1 {" ".join(extra)} resolves exactly as with '
                  '--pattern-device-candidate --app-opt Oz')
    for ui in ((),):
        what = 'standard' if ui else 'HD'
        dirname = 'build/pattern-device-candidate'
        on, explicit = config('--target', 'fm1', *CAND, *ui), config('--target', 'fm1', '--polyphony', *CAND, *ui)
        if on:
            bs = on['build_settings']
            check(on['polyphony'] and '-DBR_CAP_POLY=1' in on['cflags'] and '-DBR_CAP_POLY=0' not in on['cflags'] and
                  on['output_dir'] == dirname and bs.get('polyphony') is True and bs.get('poly_size_os_sources'),
                  f'build.py --target fm1 {what} candidate: polyphony on by default, -DBR_CAP_POLY=1, '
                  f'size-constrained (poly_size_os_sources {bs.get("poly_size_os_sources")}), {dirname}, '
                  '"polyphony": true')
            header_agrees(on, f'fm1 {what} candidate')
        if on and explicit:
            check(on == explicit, f'build.py --target fm1 {what} --polyphony resolves exactly as the default')
    for ui, dirname in (((), 'pattern-device-candidate-distribution'),):
        on = config('--target', 'fm1', *CAND, '--diagnostics', 'distribution', *ui)
        if on:
            check(on['output_dir'] == 'build/' + dirname,
                  f'build.py --target fm1 distribution {" ".join(ui) or "HD (default)"}: build/{dirname}')
    c, d = config('--target', 'fm1', '--polyphony'), config('--target', 'fm1')
    if c and d:
        check(c == d and d['polyphony'], 'build.py --target fm1 --polyphony resolves exactly as the default')
    for t in ('fm1', 'smk37'):
        c = config('--target', t, '--build-number', '3045', '--diagnostics', 'distribution', '--release', '1.0')
        if c:
            check(c['release'] == '1.0' and c['version'] == '1.0' and c['packaged'],
                  f'build.py --target {t} --release 1.0 is the instrument build, packaged')
    for t in ('fm1', 'smk37'):
        for args in (('--no-polyphony',), ('--no-polyphony', *CAND), ('--polyphony', '--no-polyphony', *CAND)):
            rc, out, err = build_py('--target', t, *args)
            check(rc == 2 and 'the build without polyphony was removed' in err and not out,
                  f'build.py --target {t} {" ".join(args)} is refused: the build without polyphony was removed')
    s_def, s_on = config('--target', 'smk37', *CAND), config('--target', 'smk37', '--polyphony', *CAND)
    if s_def and s_on:
        check(s_def == s_on, 'build.py --target smk37 --polyphony resolves exactly as the default')
        check(s_def['output_dir'] == 'build/pattern-device-candidate-smk37' and
              s_def['build_settings'].get('poly_size_os_sources') and 'polyphony' not in s_def['build_settings'],
              'build.py --target smk37 candidate: size-constrained, build/pattern-device-candidate-smk37, '
              'polyphony enabled by default')
        header_agrees(s_def, 'smk37 candidate')


def without_hd(output_dir):
    """the output directory without an old hd suffix: build/hd -> build, build/hd-smk37 -> build/smk37,
    build/x-hd[-smk37] -> build/x[-smk37] (HD outputs no longer carry it: the result must equal the input)"""
    if '/' not in output_dir:
        return output_dir
    head, name = output_dir.rsplit('/', 1)
    parts = name.split('-')
    if 'hd' in parts:
        parts.remove('hd')
    return '/'.join([head] + (['-'.join(parts)] if parts else []))


def ui_checks():
    """HD is the only interface of both targets; --ui-standard (the removed standard interface) is refused"""
    modes = {'plain': (), 'distribution': ('--diagnostics', 'distribution'), 'candidate': CAND,
             'distribution candidate': CAND + ('--diagnostics', 'distribution'),
             'target experiment': ('--pattern-target-experiment',)}
    for t in ('fm1', 'smk37'):
        for what, args in modes.items():
            d = config('--target', t, *args)
            h = config('--target', t, *args, '--ui-hd')
            if not (d and h):
                continue
            check(d == h, f'build.py --target {t} {what}: --ui-hd resolves exactly as the default')
            check('-DBR_UI_HD=1' in d['app_defines'] and d['build_settings']['ui_hd'] is True and
                  d['output_dir'] == without_hd(d['output_dir']),
                  f'build.py --target {t} {what}: default is HD (-DBR_UI_HD=1, "ui_hd": true, {d["output_dir"]})')
            rc, out, err = build_py('--target', t, *args, '--ui-standard')
            check(rc == 2 and 'the standard interface was removed' in err and not out,
                  f'build.py --target {t} {what} --ui-standard is refused: the standard interface was removed')
        rc, out, err = build_py('--target', t, '--ui-hd', '--ui-standard')
        check(rc == 2 and 'not allowed with' in err and not out, f'build.py --target {t} --ui-hd --ui-standard is refused')


def build_py_checks():
    for option in ('--force-incomplete-target', '--dsp-opt=O3', '--experimental-gpio-compact',
                   '--experimental-gpio-shadow', '--experimental-expired-pwm', '--pattern-project-ui-target-experiment'):
        rc, _, err = build_py(option)
        check(rc == 2 and 'unrecognized arguments' in err and option in err, f'{option} is an unknown switch')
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
        check(c['target'] == 'fm1' and c['product_define'] == '-DBR_PRODUCT=BR_PRODUCT_ID_FM1' and
              c['identity'] == 'FM-1_9261389' and c['app_slot_hex'] == '0x8DFBC' and c['package_layout'] == 'fm1' and
              c['polyphony'] and c['output_dir'] == 'build/pattern-device-candidate' and c['link_ready'] and
              '-DBR_CAP_POLY=1' in c['cflags'] and '-DBR_INSTRUMENT_BUILD=1' in c['cflags'],
              'build.py default target is fm1: FM-1 define, FM-1_9261389, slot 0x8DFBC, fm1 layout, the instrument '
              'build with polyphony, build/pattern-device-candidate')
    c = config('--target', 'smk37')
    if c:
        check(c['target'] == 'smk37' and c['product_define'] == SMK and c['identity'] == 'SMK-37 Pro_9650001' and
              c['app_slot_hex'] == '0x97400' and c['package_layout'] == 'smk37' and c['polyphony'] and
              '-DBR_CAP_POLY=1' in c['cflags'] and '-DBR_INSTRUMENT_BUILD=1' in c['cflags'],
              'build.py --target smk37: SMK define, SMK-37 Pro_9650001, slot 0x97400, smk37 layout, the instrument '
              'build with polyphony')
    c = config('--target', 'smk37', '--pattern-device-candidate', '--app-opt', 'Oz')
    if c:
        check(c['polyphony'] and '-DBR_CAP_POLY=1' in c['cflags'] and '-DBR_CAP_POLY=0' not in c['cflags'],
              'build.py --target smk37 --pattern-device-candidate: poly on (-DBR_CAP_POLY=1)')
    poly_checks()
    ui_checks()
    # a switch collapsed out of the source is refused as a --define; a kept bench switch is not
    for define in ('BR_SEQ_2X8=0', 'BR_CAP_READER=0', 'BR_FILTER_LADDER'):
        rc, out, err = build_py('--define', define)
        check(rc == 2 and 'this switch was removed from the source' in err and not out,
              f'build.py --define {define}: a removed switch is refused')
    rc, _, err = build_py('--define', 'BR_IDLE_STAGE_TICKS=1')
    check(rc == 0, f'build.py --define BR_IDLE_STAGE_TICKS=1: the kept profiler switch is accepted\n{err}')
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
    from test_build_guards import check_guards
    check_guards()
    header_checks()
    build_py_checks()
    if FAILED:
        raise SystemExit(f'{len(FAILED)} product switch check(s) failed')
    print('product switch: product.h selection, capabilities and guards; build.py targets: passed')
