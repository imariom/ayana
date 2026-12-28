#!/usr/bin/env python3
"""The Hexfield sample (TODO 6.4 and 6.7, D-377, D-380): its files are what tools/samples/gen_hexfield.py writes, and played headless:

1. Left alone, the traveler gets to all the gems, on hexagons and on diamonds, the same way each time.
2. On another island as well, which N makes.
3. A click on a marked cell takes a turn; one on the sea doesn't.

    test_hexfield.py PLAYER REPO_DIR
"""

import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from check import Check

WATCH = ["Game.script.turns", "Game.script.found", "Game.script.islands", "Traveler.position"]
ALONE = ["--hold", "a@0.5-0.6"]
OTHER = ["--hold", "tab@0.2-0.3"]
NEW = ["--hold", "n@0.3-0.4"]


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-hexfield-") as tmp:
        c = Check(player, repo, "Hexfield", tmp)
        c.as_written()
        with ThreadPoolExecutor(4) as pool:
            def play(seconds, *options):
                return pool.submit(c.play, seconds, "--screen", "1280x720", *options, watch=WATCH)
            runs = {"hexagons": play(60, *ALONE), "again": play(60, *ALONE), "diamonds": play(60, *OTHER, *ALONE), "another": play(60, *NEW, *ALONE)}
            click = play(3, "--mouse", "970,385@0.5", "--hold", "mouse_left@0.6-0.7")
            sea = play(3, "--mouse", "20,20@0.5", "--hold", "mouse_left@0.6-0.7")
        got = {name: run.result() for name, run in runs.items()}
        for name, (watch, log) in got.items():
            if watch["Game.script.found"] != 5 or "All gems in" not in log:
                c.fail(f"{name}: not all gems were found: {watch}\n{log[-800:]}")
        if got["hexagons"][0] != got["again"][0]:
            c.fail(f"the same island went another way: {got['hexagons'][0]}, {got['again'][0]}")
        if got["another"][0]["Game.script.islands"] != 2:
            c.fail("N didn't make another island")
        turns = click.result()[0]["Game.script.turns"], sea.result()[0]["Game.script.turns"]
        if turns != (1, 0):
            c.fail(f"a click on a marked cell and one on the sea took {turns} turns")
        print("ok", {name: watch["Game.script.turns"] for name, (watch, _) in got.items()})
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
