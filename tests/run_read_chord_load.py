#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only sampler against a simulated MIDI link, with no device access."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fm1_install import HS_QUERY, pack7, unpack7
from read_chord_load import capture, sample, summary


def packet(cmd, body):
    data = bytes([0, 0x59, cmd, len(body), 0, 0]) + body + bytes([~sum(body) & 255])
    return b"\xf0" + pack7(data) + b"\xf7"


class Link:
    def __init__(self, corrupt=False):
        self.sent = []
        self.corrupt = corrupt

    def drain(self):
        self.reply = None

    def send(self, data):
        self.sent.append(unpack7(data[1:-1])[2])
        cmd = self.sent[-1]
        if data == HS_QUERY:
            self.reply = packet(0x11, b"FM-1_9673989".ljust(27, b"\0"))
        elif cmd == 0x60:
            self.reply = packet(cmd, struct.pack("<11I", 70512, 103400, 3, 850, 0, 0, 0, 0, 71000, 258, 0))
        else:
            assert cmd == 0xbe
            body = struct.pack("<13I", 1, 7, 0x80010203, 18, 1, 2, 3, 6,
                               0xffffff00, 0x0002ffff, 60, 72 << 16, 7)
            self.reply = packet(cmd, body)
            if self.corrupt:
                self.reply = self.reply[:-2] + bytes([self.reply[-2] ^ 1, 0xf7])
        return True

    def read(self, timeout):
        return self.reply


class Sampler(unittest.TestCase):
    def test_identity_and_commands(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "song.jsonl"
            link = Link()
            with self.assertRaises(ValueError):
                capture(link, "FM-1_967", 0.001, 1000, out)
            self.assertEqual(link.sent, [0x11])
            self.assertFalse(out.exists())
            result = capture(link, "FM-1_9673989", 0.001, 1000, out)
            self.assertEqual(result["refusals"], 0)
            self.assertEqual(link.sent[2:], [0x60, 0xbe] * result["samples"])
            rows = [json.loads(line) for line in out.read_text().splitlines()]
            self.assertEqual(len(rows), result["samples"])
            self.assertEqual(rows[0]["voices"], [[0, 60]] + [None] * 5 + [[2, 72]])
            self.assertEqual([rows[0][key] for key in ("room", "room_stamp", "room_overrun_byte",
                                                      "ewma_ticks", "overruns_boot")], [3, 32769, 2, 71000, 258])
            with self.assertRaises(FileExistsError):
                capture(link, "FM-1_9673989", 0.001, 1000, out)

    def test_checksum(self):
        with self.assertRaises(ValueError):
            sample(Link(corrupt=True))

    def test_wrap_and_reset(self):
        row = sample(Link())
        a = dict(row, elapsed_s=0, blocks=0xfffffff0, refusals=0xfffffffe)
        b = dict(row, elapsed_s=1, blocks=156, refusals=3)
        result = summary([a, b])
        self.assertEqual((result["blocks"], result["refusals"]), (172, 5))
        self.assertIsNone(result["new_worst_ticks"])
        self.assertIsNone(summary([a, dict(b, overruns_boot=0xffffffff)])["overruns"])
        with self.assertRaises(ValueError):
            summary([b, dict(b, elapsed_s=2, blocks=10)])


if __name__ == "__main__":
    unittest.main()
