#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Sample a running JamesOS 1.1 instrument without changing its state.

Use fm1_install.py --info first. Supply the exact identity and both-way port.
The only requests sent are the identity query, audio load (0x60) and chord
voices (0xBE). Start and stop music separately. Each JSON line contains a
pair of successive snapshots. The output file must be new.
"""
import argparse
import json
import math
import statistics
import struct
import time
from pathlib import Path

from fm1_install import MidoBackend, counts_halves, handshake, pack7, unpack7

COUNTERS = ("starts", "refusals", "steals", "kills")
HALF_TICKS = 24_000_000 * 256 / 44_100


def read_words(link, command):
    length = {0x60: 44, 0xBE: 52}[command]
    prefix = bytes([0, 0x59, command])
    link.drain()
    if not link.send(b"\xf0" + pack7(prefix + b"\0\0\0\xff") + b"\xf7"):
        raise OSError("MIDI send failed")
    until = time.monotonic() + 1.0
    while (left := until - time.monotonic()) > 0:
        packet = link.read(left)
        if packet is None:
            break
        if not packet.startswith(b"\xf0") or not packet.endswith(b"\xf7"):
            continue
        data = unpack7(packet[1:-1])
        if data[:3] != prefix:
            continue
        if (len(data) != length + 7 or int.from_bytes(data[3:5], "little") != length
                or data[-1] != (~sum(data[6:-1]) & 255)):
            raise ValueError(f"Invalid 0x{command:02X} length or checksum")
        return struct.unpack_from(f"<{length // 4}I", data, 6)
    raise TimeoutError(f"No 0x{command:02X} reply")


def sample(link):
    load = read_words(link, 0x60)
    chord = read_words(link, 0xBE)
    if chord[:2] != (1, 7):
        raise ValueError(f"Unsupported chord schema or voice count {chord[:2]}")
    parts = struct.pack("<II", *chord[8:10])
    notes = struct.pack("<II", *chord[10:12])
    return {
        "blocks": load[3], "last_ticks": load[0], "worst_ticks": load[1],
        "ewma_ticks": load[8], "overruns_boot": load[9], "clock_stop": load[10],
        "room": chord[2] & 255, "room_overrun_byte": (chord[2] >> 8) & 255,
        "room_stamp": chord[2] >> 16, **dict(zip(COUNTERS, chord[3:7])),
        "lent_delay_mask": chord[7], "lender_mask": chord[12],
        "voices": [None if parts[v] == 255 else [parts[v], notes[v]] for v in range(7)],
    }


def summary(rows):
    if len(rows) < 2:
        raise ValueError("At least two snapshots are required")
    first, last = rows[0], rows[-1]
    blocks = (last["blocks"] - first["blocks"]) & 0xffffffff
    duration = last["elapsed_s"] - first["elapsed_s"]
    if any(b["overruns_boot"] < a["overruns_boot"] or b["worst_ticks"] < a["worst_ticks"]
           or ((b["blocks"] - a["blocks"]) & 0xffffffff) > (b["elapsed_s"] - a["elapsed_s"] + 2) * 44_100 / 256
           for a, b in zip(rows, rows[1:])):
        raise ValueError("Counter reset or reboot during capture. Repeat the measurement.")
    ewma = [r["ewma_ticks"] for r in rows]
    return {
        "samples": len(rows), "seconds": round(duration, 3), "blocks": blocks,
        **{key: (last[key] - first[key]) & 0xffffffff for key in COUNTERS},
        "overruns": (None if last["overruns_boot"] == 0xffffffff
                     else last["overruns_boot"] - first["overruns_boot"]),
        "room_zero_samples": sum(r["room"] == 0 for r in rows),
        "mean_sampled_ewma_ticks": round(statistics.mean(ewma), 1),
        "mean_sampled_ewma_pct": round(100 * statistics.mean(ewma) / HALF_TICKS, 2),
        "max_sampled_ewma_ticks": max(ewma),
        "max_sampled_last_ticks": max(r["last_ticks"] for r in rows),
        "new_worst_ticks": last["worst_ticks"] if last["worst_ticks"] > first["worst_ticks"] else None,
    }


def capture(link, identity, seconds, hz, path):
    observed = handshake(link)
    if (observed is None or observed.loader or not counts_halves(observed.text)
            or observed.text != identity):
        raise ValueError(f"Expected {identity}, got {observed.text if observed else 'no reply'}")
    rows = []
    with path.open("x") as out:
        start = time.monotonic()
        while True:
            row = sample(link)
            row.update(identity=identity, elapsed_s=round(time.monotonic() - start, 6))
            rows.append(row)
            print(json.dumps(row, separators=(",", ":")), file=out, flush=True)
            if row["elapsed_s"] >= seconds and len(rows) >= 2:
                break
            time.sleep(min(1 / hz, max(0, seconds - row["elapsed_s"])))
    return summary(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--identity", required=True)
    parser.add_argument("--port", required=True)
    parser.add_argument("--seconds", type=float, default=30)
    parser.add_argument("--hz", type=float, default=4, help="maximum pairs per second (default 4)")
    parser.add_argument("--out", type=Path, required=True, help="new JSONL file")
    args = parser.parse_args()
    if not all(math.isfinite(x) and x > 0 for x in (args.seconds, args.hz)):
        parser.error("seconds and hz must be positive and finite")
    backend = MidoBackend()
    if args.port not in backend.input_names() or args.port not in backend.output_names():
        parser.error("The exact port must be present for both MIDI input and output")
    link = backend.open(args.port, args.port)
    try:
        print(json.dumps(capture(link, args.identity, args.seconds, args.hz, args.out), indent=2))
    finally:
        link.close()


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as err:
        raise SystemExit(str(err))
