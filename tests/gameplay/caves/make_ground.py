#!/usr/bin/env python3
"""Writes project/Assets/Ground.terrain: a flat ground 5 units up, with a closed passage 3 wide under its middle and a hole in a corner (D-468)."""

import math
import os
import struct
import zlib

N = 65
blocks = {}
for x in range(N - 1):
    for up in range(32):
        for z in range(N - 1):
            dx = max(abs(x - 32) - 10, 0)
            away = math.sqrt(dx * dx + (up - 10) ** 2 + (z - 32) ** 2) - 3
            byte = max(0, min(255, int(128 + away * 63.5 + 0.5)))
            if byte < 255:
                blocks.setdefault((x // 16, up // 16, z // 16), bytearray(b"\xff" * 4096))[up % 16 * 256 + z % 16 * 16 + x % 16] = byte
high = 32768
steps = [high] + [0] * (N * N - 1)
plain = bytes(s & 255 for s in steps) + bytes(s >> 8 for s in steps) + b"\xff" * (N * N) + b"\0" * (N * N * 3)
plain += bytes(1 if 50 <= i % N <= 54 and 50 <= i // N <= 54 else 0 for i in range(N * N))
plain += struct.pack("<II", 30, len(blocks)) + b"".join(struct.pack("<HHH", *at) + bytes(blocks[at]) for at in sorted(blocks))
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "project", "Assets", "Ground.terrain"), "wb") as f:
    f.write(b"AYTERR2\n" + struct.pack("<III", 1, 4 | 8, len(plain)) + zlib.compress(plain, 9))
