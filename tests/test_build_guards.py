# SPDX-License-Identifier: GPL-3.0-only
"""The link and verifier checks fail before packaging. No firmware or toolchain needed."""
from contextlib import redirect_stderr
import io
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from unittest.mock import patch


def retained_layout(c):
    def table(development=False):
        return "".join(f"{c.NOINIT_BASE + offset:08x} g     O .noinit\t{size:08x} "
                       f"{names[-1 if development else 0]}\n" for offset, size, *names in c.RETAINED_RECORDS)
    def extra(address, length=16):
        return f"{address:08x} l     O .noinit.tail\t{length:08x} extra\n"
    text = table()
    assert "01c7c040 g     O .noinit\t0000000c bootguard\n" in text
    assert c.retained_layout_errors(text) == c.retained_layout_errors(table(True)) == []
    # Only the retained prefix is fixed. The arena after it is working space.
    assert not c.retained_layout_errors(text + extra(0x01C7CD38, 8192))
    for changed in (text.replace("bootguard", "renamed"),
                    text.replace("01c7c040", "01c7c044"),
                    text.replace("0000000c bootguard", "00000008 bootguard"),
                    text + text.splitlines()[0],
                    text + extra(0x01C7CD34),
                    text + extra(0x01C7FD48),
                    text + extra(0x01C7CD40) + extra(0x01C7CD44)):
        assert c.retained_layout_errors(changed), changed


def chord_headers(b):
    size = f"{b.APP_XIP + 4:08x} g     O .text\t00000004 plaits_state_header_bytes\n"
    first = "01c10000 l     O .bss\t00001000 br_chord_header0\n"
    second = "01c11000 l     O .bss\t00001000 br_chord_header1\n"
    symbols = size + first + second
    image = bytes(4) + (3992).to_bytes(4, "little")
    b.check_chord_headers(symbols, image)
    b.check_chord_headers(symbols, bytes(4) + (4096).to_bytes(4, "little"))
    for table, binary in ((symbols, bytes(4) + (4104).to_bytes(4, "little")),
                          (symbols, image[:-1]), (symbols, bytes(8)),
                          (symbols.replace(".text", ".data"), image),
                          (symbols.replace("01c11000", "01c11004"), image),
                          (symbols.replace("1000 br_chord_header0", "0f90 br_chord_header0"), image),
                          (symbols.replace("1000 br_chord_header1", "0f90 br_chord_header1"), image),
                          (symbols + size, image), (first + second, image), (size + first, image)):
        try:
            b.check_chord_headers(table, binary)
        except ValueError:
            continue
        raise AssertionError((table, binary))


def verifier(b):
    # Schedule and link must not see an object the compiler's second pass rejected.
    output = "build/plaits_upstream_plaits_dsp_unit.cc.o"
    for rc, out, err in ((1, "", "verification error"), (0, "", "Bad machine code"),
                         (0, "Bad machine code", ""), (0, "", "warning only")):
        calls = []
        def compiler(cmd, **kwargs):
            calls.append(cmd)
            if "-verify-machineinstrs" in cmd:
                assert "-mllvm" in cmd and cmd[cmd.index("-o") + 1] != output
                return subprocess.CompletedProcess(cmd, rc, out, err)
            return subprocess.CompletedProcess(cmd, 0, "", "")
        with (TemporaryDirectory() as tmp, patch.dict(os.environ, FM1_LLVM_VERIFY=tmp),
              patch.object(b, 'llvm_pre', side_effect=lambda tool, args: args),
              patch.object(b, 'llvm_rewrite', side_effect=lambda tool, args, cmd: (cmd, True)),
              patch.object(b, 'llvm_dropin', return_value=None),
              patch.object(b, 'toolchain', return_value=Path(tmp)),
              patch.object(b, 'use_docker', return_value=False),
              patch.object(b.subprocess, 'run', side_effect=compiler), redirect_stderr(io.StringIO())):
            try:
                b.tc_all(("cc", "-c", "unit.cc", "-o", output))
            except SystemExit as exc:
                assert err != "warning only" and "machine verifier failed" in str(exc)
                assert len(calls) == 2
                assert out + err in next(Path(tmp).glob("*.FAIL")).read_text()
                assert not list(Path(tmp).glob("*.ok"))
            else:
                assert err == "warning only" and len(calls) == 3
                assert "firmware/plaits/build/r3_schedule.py" in calls[-1]
                assert len(list(Path(tmp).glob("*.ok"))) == 1


def master_finish(b):
    fusion, stream = "-DBR_AUDIO_FUSION_ONLY_BUILD", "-DBR_FX_FINISH_MASTER_STREAM"
    for flags, enabled in (([], True), ([fusion, stream + "=0"], False), ([fusion + "=1", stream], True)):
        with patch.object(b, "CFLAGS", flags):
            assert b.master_finish_stream_enabled() is enabled, flags
    for flags in ([fusion + "=0", stream + "=0"], [stream, stream + "=0"], [stream + "=UNKNOWN"]):
        with patch.object(b, "CFLAGS", flags):
            try:
                b.master_finish_stream_enabled()
            except SystemExit as exc:
                assert flags[0].split("=")[0][2:] in str(exc)
            else:
                raise AssertionError(flags)


def check_guards():
    import build
    retained_layout(build.check_runtime_ram)
    chord_headers(build)
    verifier(build)
    master_finish(build)
    print("NOINIT legacy layout, append bounds, chord headers, machine verifier failures and master finish selectors passed")
