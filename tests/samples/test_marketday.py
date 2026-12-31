#!/usr/bin/env python3
"""The Market Day sample (TODO 6.8 and 6.11, D-382, D-386): its files are what tools/samples/gen_marketday.py writes, and played headless:

1. The crowd goes from stall to stall, none of it in the fountain, and the shopper gets everything on the list.
2. The settings menu, used with the mouse: each setting does something, and all are still there in the next game.
3. The tower's bell strikes, and shakes the picture. That less motion holds it still is the engine's work, and tested with it.

    test_marketday.py PLAYER REPO_DIR
"""

import os
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from check import Check

SETTINGS = ["=accessibility.text_scale()", "=captions.enabled()", "=accessibility.reduce_motion()", "=accessibility.color_filter()", "=text.language()"]


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-market-") as tmp:
        c = Check(player, repo, "MarketDay", tmp)
        c.as_written("-") # the Navigation Mesh is checked in tests/test_navigation.cpp
        saves = os.path.join(tmp, "saves")

        def play(seconds, keys, *options, watch):
            return c.play(seconds, *(a for k in keys for a in ("--hold", k)), *options, watch=watch)

        def settings():
            clicks = [a for click in ("Open Settings@0.5", "Captions@1", "Less Motion@1.5", "Next Colors@2", "Next Colors@2.5", "Next Language@2.8", "Close Settings@3.2") for a in ("--click", click)]
            first = play(4, [], *clicks, "--save-dir", saves, watch=[*SETTINGS, "=game.state.menu"])[0]
            return first, play(1, [], "--save-dir", saves, watch=SETTINGS)[0]
        with ThreadPoolExecutor(3) as pool:
            keys = ["d@0.2-2.3", "w@2.3-9.8", "a@10-14.6", "w@14.6-16.8", "s@18-22.2"] + [f"e@{t / 2}-{t / 2 + 0.1}" for t in range(3, 46)]
            inside = "=(function() local n = 0 for _, e in scene.find_all('Kind') do if vector.magnitude(e.position) < 2.6 then n += 1 end end return n end)()"
            shopping = pool.submit(play, 23, keys, watch=["=game.state.bought", "=game.state.visits", "=game.state.people", inside])
            chosen = pool.submit(settings)
            plain = pool.submit(play, 7, [], watch=["=camera.shaking()", "=game.state.strikes"])
        watch, log = shopping.result()
        if watch["=game.state.bought"] != 5 or "The list is done" not in log:
            c.fail(f"the shopper didn't get everything: {watch}")
        if watch["=game.state.people"] != 240 or watch["=game.state.visits"] < 40 or watch[inside] != 0:
            c.fail(f"the crowd doesn't go round the stalls: {watch}")
        first, second = chosen.result()
        want = [1, False, True, "deuteranopia", "hi"]
        if [first[k] for k in SETTINGS] != want or first["=game.state.menu"]:
            c.fail(f"the menu didn't set what was clicked: {first}")
        if [second[k] for k in SETTINGS] != want:
            c.fail(f"the settings weren't kept: {second}")
        bell = plain.result()[0]
        if bell["=game.state.strikes"] != 1 or not bell["=camera.shaking()"]:
            c.fail(f"the bell should strike and shake the picture: {bell}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
