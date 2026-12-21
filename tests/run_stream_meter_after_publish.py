#!/usr/bin/env python3
"""Compare stream metering, output and compressor state; no hardware."""
from pathlib import Path
import subprocess, platform
from run_finalize_single_key import FLAGS, INCLUDES
ROOT=Path(__file__).resolve().parents[1]
out=ROOT/'build/stream-meter-after-publish-test'
out.mkdir(parents=True,exist_ok=True)
objects=sorted((ROOT/'build/host/braids').glob('*.o'))+sorted((ROOT/'build/host/plaits_reference').glob('*.o'))
if not objects: raise RuntimeError('Compatible host DSP objects required')
linker='-Wl,-dead_strip' if platform.system()=='Darwin' else '-Wl,--gc-sections'
with (out/'compile.log').open('w') as log:
 planner=out/'planner.o'
 subprocess.run(['cc',*FLAGS,*INCLUDES,'-c','firmware/src/audio_fixed8_plan_unit.c','-o',str(planner)],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,check=True)
 for fold in (0,1):
  # Only the shipping folded mixer retains intact track rows for the USB tap.
  # Keep both meter variants of the destructive legacy mixer as mix-only controls.
  source_flags = [] if fold else ['-UBR_USB_TRACK_CAPTURE']
  for value in (0,1,2):
   binary=out/f'variant-{fold}-{value}'
   # The last binary adds the returns in the worker as a reference.
   returns = ['-DBR_TEST_WORKER_RETURNS=1'] if value == 2 else []
   subprocess.run(['c++','-x','c',*FLAGS,*INCLUDES,*source_flags,*returns,f'-DBR_COMP_FINISH_SUM_FOLD={fold}',f'-DBR_FX_STREAM_METER_AFTER_PUBLISH={int(bool(value))}','tests/test_stream_meter_after_publish.c','-x','none',str(planner),*map(str,objects),linker,'-o',str(binary)],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,check=True)
  result=[subprocess.check_output([str(out/f'variant-{fold}-{v}')],cwd=ROOT) for v in (0,1,2)]
  if len(set(result)) != 1: raise SystemExit(f'FAIL fold={fold}: {result}')
  print(f'PASS fold={fold}: {result[0].decode().strip()}')
