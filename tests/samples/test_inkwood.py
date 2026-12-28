#!/usr/bin/env python3
"""The Inkwood sample (TODO 6.5 and 6.6, D-378, D-379): its files are what tools/samples/gen_inkwood.py writes, and played headless with keys:

1. The wanderer walks over the hills, rides the raft along its curve over the ravine, and gets all the fireflies with the lantern.
2. Walking on without the raft ends in the ravine, and back before it.
3. Rocks close the wood at both ends.

    test_inkwood.py PLAYER REPO_DIR
"""

import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from check import Check

WATCH = ["Wanderer.position", "=game.state.found"]


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-inkwood-") as tmp:
        c = Check(player, repo, "Inkwood", tmp)
        c.as_written()
        with ThreadPoolExecutor(5) as pool:
            def play(seconds, *keys):
                return pool.submit(c.play, seconds, *(a for k in keys for a in ("--hold", k)), watch=WATCH)
            whole = play(33.5, "d@0.1-15", "space@13.5-13.6", "d@17.6-18", "d@21.9-33.4")
            on_raft = play(20, "d@0.1-15", "d@17.6-18")
            first_end, last_end = play(12, "a@0.1-12"), play(38, "d@0.1-15", "d@17.6-18", "d@21.9-38")
            into = play(18.5, "d@0.1-16.5")
        watch, log = whole.result()
        if watch["=game.state.found"] != 7 or "All the fireflies are found" not in log or watch["Wanderer.position"][0] < 78:
            c.fail(f"the wanderer didn't get to all the fireflies: {watch}")
        x, y = on_raft.result()[0]["Wanderer.position"][:2]
        if not (42.5 < x < 46 and y > 2):
            c.fail(f"the raft didn't carry the wanderer: {x}, {y}")
        x, y = into.result()[0]["Wanderer.position"][:2]
        if not (36 < x < 39 and y > -1):
            c.fail(f"the wanderer isn't back before the ravine: {x}, {y}")
        first, last = first_end.result()[0]["Wanderer.position"], last_end.result()[0]["Wanderer.position"]
        if not (-13 < first[0] < -11 and 83 < last[0] < 85):
            c.fail(f"the wood isn't closed at its ends: {first}, {last}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
