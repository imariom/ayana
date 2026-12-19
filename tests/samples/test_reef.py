#!/usr/bin/env python3
"""The Reef sample (TODO 4.24, D-299): its files are what tools/samples/gen_reef.py writes, and played headless
for a few seconds its kelp sways and its fish swim, bending on their bones, without an error.

    test_reef.py PLAYER REPO_DIR
"""

import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib


def pixels(data: bytes) -> bytes:
    """A PNG's header and decompressed rows: zlib builds differ in what they write for the same rows (Windows'
    Python has its own), so pictures compare by what they show."""
    head, body, at = b"", b"", 8
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind == b"IHDR":
            head = data[at + 8:at + 8 + size]
        elif kind == b"IDAT":
            body += data[at + 8:at + 8 + size]
        at += 12 + size
    return head + zlib.decompress(body)


NUMBER = re.compile(rb"-?\d+(?:\.\d+)?")


def numbers_close(x: bytes, y: bytes) -> bool:
    """The same text, its numbers within one in their fourth decimal: the generator's sines and roots can come out a
    last bit apart on another system or Python, which may round a fourth decimal the other way."""
    if NUMBER.split(x) != NUMBER.split(y):
        return False
    return all(abs(float(a) - float(b)) <= 1.5e-4 for a, b in zip(NUMBER.findall(x), NUMBER.findall(y)))


def same(a: str, b: str) -> bool:
    """Whether two files say the same: text whatever its line endings (a Windows checkout may have CRLF) and nearly
    whatever its last decimals, pictures by their pixels."""
    if not os.path.exists(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        x, y = fa.read(), fb.read()
    if a.endswith(".png"):
        return pixels(x) == pixels(y)
    return numbers_close(x.replace(b"\r\n", b"\n"), y.replace(b"\r\n", b"\n"))


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Reef")
    with tempfile.TemporaryDirectory(prefix="ayana-reef-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_reef.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_REEF_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Reef/{rel} isn't what gen_reef.py writes: run it again")
        project = os.path.join(tmp, "Reef")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "3"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
