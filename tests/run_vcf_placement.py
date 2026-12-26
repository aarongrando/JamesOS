#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check VCF placement and decoded calls without a device or a compiler."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import check_runtime_ram as ram


class VcfPlacement(unittest.TestCase):
    def setUp(self):
        self.filter, = ram.VCF_RAM_SYMBOL_ALLOWLIST
        self.symbols = {
            "_ra_start": (0x100, ".ram_audio", False),
            "_ra_end": (0x200, ".ram_audio", False),
            self.filter: (0x110, ".ram_audio", True),
            ram.VCF_PREPARE: (0x300, ".text", True),
            ram.VCF_OSCILLATOR: (0x400, ".text", True),
            ram.VCF_HELD: (0x500, ".text", True),
            ram.VCF_MOVING: (0x600, ".text", True),
        }
        self.dis = f"""{self.filter}:
 110: c8 00 call r8
{ram.VCF_PREPARE}:
 300: 80 ea 00 00 call 252 <{ram.VCF_OSCILLATOR} : 400 >
{ram.VCF_OSCILLATOR}:
 400: 80 ea 00 00 call 252 <{ram.VCF_HELD} : 500 >
 404: 80 ea 00 00 call 504 <{ram.VCF_MOVING} : 600 >
{ram.VCF_HELD}:
 500: 00 00 r0 = 0
{ram.VCF_MOVING}:
 600: 00 00 r0 = 0
"""

    def audit(self):
        with patch.object(ram, "_read_linked", return_value=(self.symbols, self.dis, {})):
            return ram.audit_vcf(ROOT, {"FM1_PLAITS_VCF_RENDER_RAM": 1})["errors"]

    def test_held_filter_and_both_flash_paths(self):
        self.assertEqual(self.audit(), [])

    def test_missing_ram_filter(self):
        del self.symbols[self.filter]
        self.assertIn("missing required VCF RAM function: " + self.filter, self.audit())

    def test_filter_direct_call_to_flash(self):
        self.dis = self.dis.replace("call r8", f"call 492 <{ram.VCF_PREPARE} : 300 >")
        self.assertTrue(any("escapes RAM" in e for e in self.audit()))

    def test_oscillator_moved_into_ram(self):
        self.symbols[ram.VCF_HELD] = (0x150, ".ram_audio", True)
        self.assertTrue(any("must run in XIP" in e for e in self.audit()))

    def test_moving_call_with_wrong_address(self):
        self.dis = self.dis.replace(" : 600 >", " : 500 >")
        self.assertTrue(any("missing direct VCF XIP edge" in e for e in self.audit()))

    def test_empty_held_body(self):
        self.dis = self.dis.replace(" 500: 00 00 r0 = 0", "")
        self.assertTrue(any("function or body" in e for e in self.audit()))


if __name__ == "__main__":
    unittest.main()
