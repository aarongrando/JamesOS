#!/usr/bin/env python3
"""The MIDI clock follower with pulses a host delivered together (firmware/src/midi_clock.h alone).
Host only; never accesses hardware."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix="fm1-clock-together-") as tmp:
    for opt in ("-O0", "-O2"):
        exe = Path(tmp) / ("clock-together" + opt)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", opt,
                        "-fsanitize=address,undefined", "-I", str(root / "firmware/src"),
                        str(root / "tests/test_midi_clock_together.c"), "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
