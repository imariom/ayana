"""Whether a file that a sample's generator writes now is the one in the repository (tests/samples). Python's zlib, sines and roots differ a little from one
system to another, so pictures are compared by their pixels, sounds by their samples and text by its numbers.
"""

import array
import io
import os
import re
import struct
import sys
import wave
import zlib

NUMBER = re.compile(rb"-?\d+(?:\.\d+)?")


def pixels(data: bytes) -> bytes:
    """A PNG's size and kind, and its unpacked rows."""
    head, body, at = b"", b"", 8
    while at + 8 <= len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind == b"IHDR":
            head = data[at + 8:at + 8 + size]
        elif kind == b"IDAT":
            body += data[at + 8:at + 8 + size]
        at += 12 + size
    return head + zlib.decompress(body)


def sounds_close(x: bytes, y: bytes) -> bool:
    """16-bit WAVs whose samples are at most one step apart."""
    def read(data: bytes):
        with wave.open(io.BytesIO(data)) as w:
            samples = array.array("h", w.readframes(w.getnframes()))
            if sys.byteorder == "big":
                samples.byteswap()
            return w.getparams(), samples
    (px, sx), (py, sy) = read(x), read(y)
    return px == py and len(sx) == len(sy) and all(abs(a - b) <= 1 for a, b in zip(sx, sy))


def numbers_close(x: bytes, y: bytes) -> bool:
    """The same text, its numbers within one in their fourth decimal."""
    if NUMBER.split(x) != NUMBER.split(y):
        return False
    return all(abs(float(a) - float(b)) <= 1.5e-4 for a, b in zip(NUMBER.findall(x), NUMBER.findall(y)))


def same(a: str, b: str) -> bool:
    if not os.path.exists(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        x, y = fa.read(), fb.read()
    if x == y:
        return True
    if a.endswith(".png"):
        return pixels(x) == pixels(y)
    if a.endswith(".wav"):
        return sounds_close(x, y)
    if a.endswith(".terrain"):  # what it is, how large, and its unpacked heights, layers and caves
        head = 20 if x.startswith(b"AYTERR2") else 12
        return x[:head] == y[:head] and zlib.decompress(x[head:]) == zlib.decompress(y[head:])
    if b"\0" in x or b"\0" in y:  # any other binary file
        return False
    return numbers_close(x.replace(b"\r\n", b"\n"), y.replace(b"\r\n", b"\n"))
