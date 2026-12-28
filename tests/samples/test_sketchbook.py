#!/usr/bin/env python3
"""The Sketchbook sample (TODO 6.2, D-375): its files are what tools/samples/gen_sketchbook.py writes, and played headless with a mouse:

1. The drawing in its data files comes onto the first page.
2. A stroke on the second page draws the pixels under it, and no more; it's there again when the game is started anew.
3. Erased, brought back with Z.

    test_sketchbook.py PLAYER REPO_DIR
"""

import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from check import Check

SCREEN = ["--screen", "1280x720"]  # a pixel of the page is 10 of the screen; its top left is at (32, 16)
# Page 2, then the brush from the page's dot (10, 10) to (30, 10).
STROKE = ["--hold", "2@0.2-0.3", "--mouse", "137,121@0.5", "--hold", "mouse_left@0.6-1.2", "--mouse", "337,121@0.9"]
ERASE = ["--mouse", "137,121@1.4", "--hold", "mouse_right@1.5-2.1", "--mouse", "337,121@1.8"]


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-sketchbook-") as tmp:
        c = Check(player, repo, "Sketchbook", tmp)
        c.as_written()

        def drawn(seconds: float, *options: str, saves: str) -> tuple:
            watch, log = c.play(seconds, *SCREEN, "--save-dir", os.path.join(tmp, saves), *options, watch=["Book.script.drawn"])
            return watch["Book.script.drawn"], log
        with ThreadPoolExecutor(3) as pool:
            stroke = pool.submit(drawn, 2, *STROKE, saves="a")
            erased = pool.submit(drawn, 2.6, *STROKE, *ERASE, saves="b")
            again = pool.submit(drawn, 3, *STROKE, *ERASE, "--hold", "z@2.4-2.5", saves="c")
        for name, job, want in (("a stroke", stroke, 21), ("erased", erased, 0), ("brought back", again, 21)):
            if job.result()[0] != want:
                c.fail(f"{name}: {job.result()[0]} pixels, not {want}")
        kept, log = drawn(1, saves="a")
        if kept != 21 or "Page 2 is as you left it" not in log:
            c.fail(f"the stroke wasn't kept: {kept}\n{log[-1500:]}")
        first, _ = drawn(2.5, "--hold", "1@2-2.1", saves="d")
        if first < 5000:
            c.fail(f"the first page has only {first} pixels of its drawing")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
