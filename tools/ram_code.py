# SPDX-License-Identifier: GPL-3.0-only
"""Lossless packing for the contiguous FM-1 RAM code image.

Each token is a 0 and one literal halfword, or a 1 followed by distance
and length in halfwords. Counts are order-5 and order-0 Exp-Golomb codes
of value - 1. Bits go high to low within each little-endian halfword.
The matching startup decoder is in firmware/src/ram_code_unpack.h.
"""
import struct
import zlib
from collections import defaultdict


# Bound the encoder's search even on long runs of the same halfword.
MAX_MATCH = 128
SEARCH_DEPTH = 256


def _code(n, order):
    value = n - 1 + (1 << order)
    return '0' * (value.bit_length() - 1 - order) + bin(value)[2:]


def pack(raw):
    if not raw or len(raw) % 4 or len(raw) > 32768:
        raise ValueError("expected a nonempty word-aligned RAM code image up to 32 KiB")
    n = len(raw) // 2
    words = struct.unpack(f'<{n}H', raw)
    # Work backwards. Each candidate costs its token plus the cheapest
    # suffix. For any given length the nearest match costs least.
    positions = defaultdict(list)
    for i, word in enumerate(words):
        positions[word].append(i)
    cost = [0] * (n + 1)
    choice = [None] * n
    length_bits = [0] + [len(_code(i, 0)) for i in range(1, MAX_MATCH + 1)]
    for i in reversed(range(n)):
        earlier = positions[words[i]]
        earlier.pop()
        cost[i] = 17 + cost[i + 1]
        limit = min(n - i, MAX_MATCH)
        longest = 0
        for j in reversed(earlier[-SEARCH_DEPTH:]):
            if words[j + longest] != words[i + longest]:
                continue
            length = 1
            while length < limit and words[i + length] == words[j + length]:
                length += 1
            if length <= longest:
                continue
            distance_bits = len(_code(i - j, 5))
            for size in range(longest + 1, length + 1):
                bits = 1 + distance_bits + length_bits[size] + cost[i + size]
                if bits < cost[i]:
                    choice[i] = i - j, size
                    cost[i] = bits
            longest = length
            if longest == limit:
                break

    tokens = []
    i = 0
    while i < n:
        if choice[i] is None:
            tokens.append(f'0{words[i]:016b}')
            i += 1
        else:
            back, length = choice[i]
            tokens.append('1' + _code(back, 5) + _code(length, 0))
            i += length
    stream = ''.join(tokens)
    padded = stream + '0' * (-len(stream) % 32)
    payload = (int(padded[i:i+16], 2) for i in range(0, len(padded), 16))
    return struct.pack(f'<II{len(padded)//16}H', len(stream), zlib.crc32(raw), *payload)


def unpack(blob, size):
    """Independent build check of the final payload against the linked sections."""
    if len(blob) < 8:
        raise ValueError("truncated RAM code header")
    bits, crc = struct.unpack_from('<II', blob)
    if len(blob) != 8 + 4 * ((bits + 31) // 32):
        raise ValueError("bad RAM code length")
    stream = ''.join(f'{v:016b}' for v, in struct.iter_unpack('<H', blob[8:]))
    if '1' in stream[bits:]:
        raise ValueError("nonzero RAM code padding")
    pos = 0

    def take(width):
        nonlocal pos
        pos += width
        if pos > bits:
            raise ValueError("truncated RAM code")
        return int(stream[pos-width:pos], 2) if width else 0

    def count(order):
        width = order
        while not take(1):
            width += 1
            if width >= 15:
                raise ValueError("oversized RAM code count")
        return (1 << width) + take(width) - (1 << order) + 1

    words = []
    while pos < bits:
        if len(words) >= size // 2:
            raise ValueError("excess RAM code")
        if not take(1):
            words.append(take(16))
        else:
            back, length = count(5), count(0)
            if back > len(words) or length > size // 2 - len(words):
                raise ValueError("invalid RAM code copy")
            for _ in range(length):
                words.append(words[-back])
    raw = struct.pack(f'<{len(words)}H', *words)
    if len(raw) != size or zlib.crc32(raw) != crc:
        raise ValueError("RAM code verification failed")
    return raw
