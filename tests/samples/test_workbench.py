#!/usr/bin/env python3
"""The Workbench sample (TODO 7.2, D-409): its files are what tools/samples/gen_workbench.py writes. A parcel rides the package's belts and is pushed into
its bin, and one that nobody pushes is missed. With the sample's mods there's a gold parcel and the lights are out, and the game's page switches one off.

    test_workbench.py PLAYER REPO_DIR
"""

import json
import os
import sys
import tempfile

from check import Check

RESULT = '=json.encode(scene.find("Game"):script("game").result())'
SUN = '=scene.find("Sun").Light.intensity'
PAGE = '=ui.text("Mod Name 1") .. "|" .. ui.text("Mod State 1") .. "|" .. ui.text("Mod State 2")'


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-workbench-") as tmp:
        check = Check(player, repo, "Workbench", tmp)
        check.as_written()
        watched, _ = check.play(12, "--hold", "2@6.1-6.2", watch=[RESULT, SUN])
        result = json.loads(watched[RESULT])
        if result["score"] != 1 or result["sorted"] != 1 or result["kinds"] != 3 or not result["playing"] or float(watched[SUN]) < 1:
            check.fail(f"one push: {watched}")

        mods = os.path.join(tmp, "Workbench-1", "Mods")
        watched, _ = check.play(5, "--mods", mods, "--click", "Mods Button@1", "--click", "Mod 1@2", watch=[RESULT, SUN, PAGE])
        if json.loads(watched[RESULT])["kinds"] != 4 or float(watched[SUN]) > 0.2 or watched[PAGE] != "Gold Parcels  1.0|Off, from the next start|On":
            check.fail(f"with mods: {watched}")
        watched, _ = check.play(4, "--mods", mods, "--click", "Mods Button@1", watch=[RESULT, SUN, PAGE])
        if json.loads(watched[RESULT])["kinds"] != 3 or float(watched[SUN]) > 0.2 or watched[PAGE] != "Gold Parcels  1.0|Off|On":
            check.fail(f"with one switched off: {watched}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
