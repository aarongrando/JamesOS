#!/usr/bin/env python3
"""Check shared FX ready selection with the experiment off and on."""
from pathlib import Path
import platform
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
flags = ['-std=gnu11', '-O2', '-pthread', '-fwrapv', '-ffunction-sections',
         '-fdata-sections', '-DBR_AUDIO_C1_PREFLIGHT_SPINS=8u',
         '-DBR_AUDIO_INTERNAL_BLOCK160=0', '-DBR_AUDIO_INTERNAL_BLOCK256=1',
         '-DFM1_NATIVE_OUTPUT_32K=0', '-DFM1_NATIVE_OUTPUT_48K=0',
         '-DPLAITS_INTERNAL_SAMPLE_RATE=44100', '-DFM1_PLAITS_SOURCE_RATE_32K=0',
         '-DFM1_PLAITS_SOURCE_RATE_44100=1', '-DFM1_PLAITS_SRC_LAGRANGE4=0',
         '-DBR_FX_RATE_SIGNED_441_RECIP=0', '-DBR_FX_TAPE_WOW_DELTA_LUT=0',
         '-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=1']
linker = '-Wl,-dead_strip' if platform.system() == 'Darwin' else '-Wl,--gc-sections'
with tempfile.TemporaryDirectory(prefix='shared-fx-ready-') as tmp:
    tmp = Path(tmp)
    planner = tmp / 'planner.o'
    subprocess.run(['cc', *flags, '-c', str(root / 'firmware/src/audio_fixed8_plan_unit.c'), '-o', str(planner)], check=True)
    results = []
    for enabled, split in ((0, []), (1, []), (1, ["-DBR_AUDIO_FM1_SCHEDULER=1"])):
        exe = tmp / str(enabled)
        subprocess.run(['cc', *flags, *split, f'-DBR_AUDIO_SHARED_FX_LONGEST_READY={enabled}',
                        linker, str(root / 'tests/test_shared_fx_longest_ready.c'), str(planner),
                        '-o', str(exe), '-lm'], check=True)
        results.append(subprocess.check_output([str(exe)], text=True))
    if len(set(results)) != 1:
        raise AssertionError('Unexpected result text differs between variants')
print('PASS: shared FX ready selector variants')
