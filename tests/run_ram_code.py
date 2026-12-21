#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check the startup decoder on the host and optionally on a linked FM-1 build."""
import ctypes
import json
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import ram_code  # noqa: E402

BUILD = None


class RamCodeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        so = Path(cls.tmp.name) / "decoder.so"
        subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-shared",
                        "-fPIC", "-I", str(ROOT / "firmware/src"), "-x", "c", "-", "-o", str(so)],
                       text=True, check=True, input="""
#include "ram_code_unpack.h"
int decode(const uint16_t *src, uint32_t bytes, uint16_t *dst, uint32_t count)
{ return fm1_unpack_ram_code(src, bytes, dst, count); }
""")
        cls.decode = ctypes.CDLL(str(so)).decode
        cls.decode.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]
        cls.decode.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def check_decode(self, packet, expected, valid=True):
        dst = ctypes.create_string_buffer(b"guard!" + bytes(len(expected)) + b"guard!")
        ok = self.decode(packet, len(packet), ctypes.byref(dst, 6), len(expected) // 2)
        self.assertEqual(dst.raw[:6], b"guard!")
        self.assertEqual(dst.raw[-7:], b"guard!\0")
        self.assertEqual(ok, valid)
        if valid:
            self.assertEqual(dst.raw[6:-7], expected)
            self.assertEqual(ram_code.unpack(packet, len(expected)), expected)

    def test_round_trip(self):
        rng = random.Random(9049)
        block = bytes(rng.randrange(256) for _ in range(16384))
        for data in (b"\xff\xff\xff\xff", bytes(32768), block, block * 2,
                     bytes(range(256)) * 128, b"\x55\xaa\x00\x00" * 1024):
            with self.subTest(size=len(data)):
                packet = ram_code.pack(data)
                self.check_decode(packet, data)
                self.assertEqual(packet, ram_code.pack(data))

    def test_invalid_sizes(self):
        for data in (b"", b"\x01\x02", bytes(32772)):
            with self.assertRaises(ValueError):
                ram_code.pack(data)

    def test_layout_selection(self):
        # --print-config only needs a marker to select the LLVM build rules.
        tc = Path(self.tmp.name)
        (tc / "PI32V2_LLVM").write_text("test")
        (tc / "pi32v2/bin").mkdir(parents=True, exist_ok=True)
        (tc / "pi32v2/bin/clang").touch()
        cmd = [sys.executable, "tools/build.py", "--print-config", "--pattern-device-candidate"]
        env = dict(os.environ, JIELI_TOOLCHAIN=str(tc))
        for target in ("fm1", "smk37"):
            for mode in ("development", "distribution"):
                config = json.loads(subprocess.check_output(
                    cmd + ["--target", target, "--diagnostics", mode], cwd=ROOT, env=env))
                self.assertEqual("-DFM1_PACK_RAM_CODE=1" in config["cflags"],
                                 target == "fm1" and mode == "distribution")
        result = subprocess.run(cmd + ["--define", "FM1_PACK_RAM_CODE=0"], cwd=ROOT, env=env,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 2)
        self.assertIn("FM1_PACK_RAM_CODE", result.stderr)

    def test_bad_stream(self):
        data = b"\xab\x12" * 40
        packet = ram_code.pack(data)
        bits, = struct.unpack_from("<I", packet)
        for n in range(8 + 2 * ((bits + 15) // 16)):
            self.check_decode(packet[:n], data, False)
        for size in (*range(bits), bits + 1, 0xffffffff):
            self.check_decode(struct.pack("<I", size) + packet[4:], data, False)
        for byte in (4, 5, 6, 7, 8, 9):
            damaged = bytearray(packet)
            damaged[byte] ^= 1
            self.check_decode(bytes(damaged), data, False)
        self.check_decode(packet, data[:-4], False)
        self.check_decode(packet, data + bytes(4), False)
        # Copy at position zero, then an unterminated distance.
        for invalid in (0xc100, 0x8000):
            self.check_decode(struct.pack("<IIHH", 16, zlib.crc32(data), invalid, 0), data, False)
        # One literal and a match one halfword longer than the remaining space.
        self.check_decode(ram_code.pack(bytes(64)), bytes(62), False)
        for bad in (b"", packet[:-1], packet[:4] + bytes(4) + packet[8:]):
            with self.assertRaises(ValueError):
                ram_code.unpack(bad, len(data))

    def test_linked_image(self):
        if not BUILD:
            self.skipTest("pass the FM-1 distribution output directory to check a linked image")
        raw = (BUILD / "ramtext.bin").read_bytes() + (BUILD / "ramaudio.bin").read_bytes()
        image = (BUILD / "dinghy.bin").read_bytes()
        prefix = (BUILD / "text.bin").read_bytes() + (BUILD / "data.bin").read_bytes()
        self.assertEqual(image[:len(prefix)], prefix)
        self.assertEqual(image[len(prefix):], ram_code.pack(raw))
        self.check_decode(image[len(prefix):], raw)
        print(f"Verified {len(raw)} RAM code bytes from {len(image) - len(prefix)} packed bytes")


if __name__ == "__main__":
    BUILD = Path(sys.argv.pop(1)) if len(sys.argv) == 2 and not sys.argv[1].startswith("-") else None
    unittest.main()
