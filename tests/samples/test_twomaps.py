#!/usr/bin/env python3
"""The Two Maps sample (TODO 6.3, D-376): its files are what tools/samples/gen_twomaps.py writes, and played headless with keys, the player gets from the
start of the Tiled map through the LDtk world to its way out: over slopes, planks and the slimes, and collecting coins on the way.

    test_twomaps.py PLAYER REPO_DIR
"""

import sys
import tempfile

from check import Check

RUN = [("d", 0.1, 13.35)] + [("space", t, t + 0.1) for t in (0.5, 1.0, 1.62, 2.72, 3.22, 3.72, 4.46, 4.96, 5.46, 5.96, 6.46, 6.96, 8.9, 9.4, 10.75)]
# Up the planks of the shaft: jump, and to the right for as long as it takes.
CLIMB = [hold for t, way in ((13.95, 0.85), (15.45, 0.7), (16.95, 0.55), (18.45, 0.85), (19.95, 0.55)) for hold in (("space", t, t + 0.1), ("d", t, t + way))]


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-twomaps-") as tmp:
        c = Check(player, repo, "TwoMaps", tmp)
        c.as_written()
        keys = [a for key, start, end in RUN + CLIMB for a in ("--hold", f"{key}@{start:.2f}-{end:.2f}")]
        watch, log = c.play(21.4, *keys, watch=["=game.state.coins", "=game.state.all"])
        if "Out of the caves" not in log:
            c.fail(f"the player didn't get out\n{log[-1500:]}")
        if watch["=game.state.coins"] < 5 or watch["=game.state.all"] < 15:
            c.fail(f"coins: {watch}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
