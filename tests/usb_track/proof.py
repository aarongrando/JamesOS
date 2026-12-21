#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Opt-in host proof. Never modifies firmware or accesses hardware."""
import argparse
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SRC = ROOT / "firmware/src"
OUT = ROOT / "build/usb-track-proof"
sys.path.insert(0, str(ROOT / "tests"))
import host_target
host_target.activate("fm1", with_poly=True)
from run_drive import FLAGS


def section(text, first, end, include=False):
    a = text.index(first)
    b = text.index(end, a)
    return text[a:b + (len(end) if include else 0)] + "\n"


def once(text, before, after):
    if text.count(before) != 1:
        raise ValueError(f"expected one {before!r}")
    return text.replace(before, after)


def prepare():
    # The original DSP, platform and USB sources stay outside of the build directory.
    # Place two observations around the sum-fold mixer only in this test translation unit.
    fx = (SRC / "instrument_fx.c").read_text()
    begin = fx.index("static BR_FX_RAM_AUDIO void br_fx_finish_block(")
    start = fx.index("\n{\n", begin) + 3
    end = fx.index("\n}\n", start)
    fx = (fx[:start] + "    snapshot_before_mix(bus, n, dry_center);\n" + fx[start:end] +
          "\n    if (br_usb_track.source) ++publications;" + fx[end:])
    fx = fx[:begin] + '#include "observe.h"\n' + fx[begin:]
    (OUT / "proof_fx.c").write_text(fx)
    unit = (SRC / "instrument_audio_unit.c").read_text()
    (OUT / "proof_unit.c").write_text(once(unit, '"instrument_fx.c"', '"proof_fx.c"'))

    # Exercise the public wire format with the independent host client.
    jcp = (ROOT / "tests/test_jcp.c").read_text()
    (OUT / "client.inc").write_text(section(jcp, "static uint8_t reply[160];", "int main(void)"))

    worker = (ROOT / "tests/test_stream_meter_after_publish.c").read_text()
    worker = once(worker, '"../firmware/src/instrument_audio_unit.c"', '"proof_unit.c"')
    (OUT / "worker.inc").write_text(
        worker[:worker.index("static uint32_t test_mode,")] +
        section(worker, "#if !BR_AUDIO_FUSION_ONLY_BUILD", "static uint64_t h ="))

    # Host app with exactly the device gain/commit function below in place of its no-op.
    platform = (SRC / "platform.c").read_text()
    callback = section(platform, "static void platform_audio_block_done(int32_t *out, uint32_t n)\n{\n    (void)out;",
                       "#elif defined(DINGHY_WEB)")
    (OUT / "proof_platform.c").write_text(once(platform, callback.rstrip("\n"),
                                             'static void platform_audio_block_done(int32_t *, uint32_t);'))
    app = (SRC / "dinghy.c").read_text()
    punch = "        /* Punch-in filter and trem work on the finished mix"
    app = once(app, punch, "        simulate_worker_gain(out + 2u * off, size);\n" + punch)
    (OUT / "proof_app.c").write_text(once(app, '"platform.c"', '"proof_platform.c"'))
    host = (ROOT / "tests/poly_ui_host.h").read_text()
    host = once(host, '"../firmware/src/dinghy.c"', '"proof_app.c"')
    host = once(host, '#include "../firmware/src/instrument_audio_unit.c"',
                '#if STOCK\n#include "instrument_audio_unit.c"\n#include "observe.h"\n'
                '#else\n#include "proof_unit.c"\n#endif')
    (OUT / "proof_host.h").write_text(host)

    # Use the original functions and fields, including SET_CUR, priming and packet selection.
    usb = (SRC / "usb.c").read_text()
    state = section(usb, "#define UA_N 1024u", "} rs;\n#endif\n", True)
    control = "#if FELUCCA_UAC\n" + section(usb, "static void uac_stream(", "static void ep1_config(")
    paths = section(usb, "static __attribute__((noinline)) void uac_render_start(", "/* TIMER5, 2 kHz, also nested")
    (OUT / "uac.inc").write_text(state + control + paths)

    commit = section(platform, "/* USB AUDIO = FULL while a computer records", "/* Audio load counters in crystal ticks")
    request, = re.findall(r"^\s*br_fx_output_scale_request = (.+?);", app, re.M)
    (OUT / "commit.inc").write_text(
        once(commit, "void platform_audio_block_done(", "void device_commit(") +
        "#define WORKER_GAIN_REQUEST (" + request + ")\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    prepare()
    objects = sorted((ROOT / "build/host/braids").glob("*.o"))
    objects += sorted((ROOT / "build/host/plaits_reference").glob("*.o"))
    if not objects:
        raise SystemExit("Prepare host objects using tests/run_suite.py --config fm1 --only run_usb_audio_full")
    flags = [f for f in FLAGS if not f.startswith("-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=")]
    flags += ["-Itests", "-I" + str(HERE), "-I" + str(OUT), "-DBR_FX_GLOBAL_DELAY=1",
              "-DBR_MODEL_MOD=1", "-DBR_AUDIO_FOREGROUND_FIXED8_PLAN=1", "-DBR_MIDI_CLOCK=1",
              "-DFM1_DEVELOPMENT_DIAGNOSTICS=0"]
    if args.sanitize:
        flags += ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    hashes = set()
    local = None
    for name in ("worker", "stock", "proof"):
        exe = OUT / name
        source = "worker.c" if name == "worker" else "proof.c"
        subprocess.run(["c++", "-x", "c", *flags, f"-DBR_USB_TRACK_CAPTURE={int(name != 'stock')}", f"-DSTOCK={int(name == 'stock')}", str(HERE / source),
                        "firmware/src/audio_fixed8_plan_unit.c", "-x", "none",
                        *map(str, objects), "-o", str(exe)], cwd=ROOT, check=True)
        if name != "stock":
            subprocess.run([str(exe)], cwd=ROOT, check=True)
        if name == "worker":
            continue
        for rate in (44100, 48000):
            streams = set()
            stock = OUT / f"stock-{rate}.s16"
            for track in range(1 if name == "stock" else 5):
                stem = stock if name == "stock" else OUT / f"source-{track}-{rate}.s16"
                audio = OUT / f"local-{name}-{track}-{rate}.s32"
                result = subprocess.check_output([str(exe), str(track), str(rate), str(stem), str(audio)],
                                                 cwd=ROOT, text=True)
                print(name, result, end="", flush=True)
                hashes.add(re.search(r"local=([0-9a-f]+)", result).group(1))
                streams.add(re.search(r"usb=([0-9a-f]+)", result).group(1))
                if local is None:
                    local = audio.read_bytes()
                assert audio.read_bytes() == local
                if track == 0:
                    assert stem.read_bytes() == stock.read_bytes()
            if name == "proof":
                assert len(streams) == 5
    assert len(hashes) == 1


if __name__ == "__main__":
    main()
