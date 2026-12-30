#!/usr/bin/env python3
"""The Night Watch sample (TODO 7.3 d, D-413): its files are what tools/samples/gen_nightwatch.py writes. Then what its guards do, without a window:
they walk their rounds, see who stands behind a hedge but not who crouches there, go to where a pebble fell, and bring back whoever they catch.
And all three maps can be carried out.

    test_nightwatch.py PLAYER REPO_DIR
"""

import os
import sys
import tempfile

from check import Check

RESULT = "=scene.find('Game'):script('game').result()"


def place(at: str, more: str = ""):
    """Starts the copy in play at once, with the explorer somewhere else."""
    def change(project: str) -> None:
        with open(os.path.join(project, "Assets", "Scripts", "game.lua"), "a", encoding="utf-8") as fh:
            fh.write(f"\nlocal begin = on_start\nfunction on_start(self)\n    begin(self)\n    start(self)\n    me.position = vec({at})\n{more}\nend\n")
    return change


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-nightwatch-") as tmp:
        check = Check(player, repo, "NightWatch", tmp)
        check.as_written()

        def at(name: str) -> str:
            return f"=scene.find('{name}').position"
        # On their rounds, while the menu is open: all have left where they began, and none has gone far from its points.
        watched, _ = check.play(14, watch=[at("North Guard"), at("Yard Guard"), at("East Guard"), RESULT])
        north, yard, east, result = watched.values()
        if result["playing"] or not -17 < north[2] < -10 or north[0] < -5 or abs(yard[0]) > 8.6 or not 11 < east[0] < 16.6 or east[2] > 6:
            check.fail(f"on their rounds: {watched}")

        # A guard passes the hedge at the south. Standing behind it one is seen; crouching, one isn't.
        noticed = "=senses.sure(scene.find('Yard Guard'), scene.find('Explorer'))"
        for crouch in (False, True):
            watched, _ = check.play(5, *(("--hold", "c@0.2-0.4") if crouch else ()), watch=[noticed, RESULT], change=place("5, 0, 13.3"))
            sure, result = watched.values()
            if (sure > 0.05 or result["caught"]) == crouch:
                check.fail(f"behind the hedge, {'crouching' if crouch else 'standing'}: {watched}")

        # Whoever is caught is back at the gate, and the guard on its round.
        watched, _ = check.play(9, watch=[RESULT, at("Explorer"), "=#scene.find_all('Guard')"], change=place("-3, 0, 9.5"))
        result, explorer, guards = watched.values()
        if result["caught"] != 1 or explorer[2] < 17 or guards != 3 or not result["playing"]:
            check.fail(f"caught: {watched}")

        # A pebble from the gate: the guard of the yard goes to see.
        watched, _ = check.play(3.2, "--hold", "q@1-1.1", watch=[RESULT, "=senses.how(scene.find('Yard Guard'))", "=senses.place(scene.find('Yard Guard'))"], change=place("4.4, 0, 17"))
        result, how, where = watched.values()
        if result["pebbles"] != 4 or how != "heard" or not where or abs(where[0] - 4.4) > 1:
            check.fail(f"a pebble: {watched}")

        # From map to map and out, with the guards sent home before each.
        tour = "\n".join(f"    timer.after({i * 0.6 + 0.4}, function() for _, g in scene.find_all('Guard') do g:script('guard').home(g) end me.position = vec({x}, 0, {z}) end)"
                         for i, (x, z) in enumerate(((14.3, -15.5), (-14.3, -14), (1.2, 0), (0, 18.4))))
        watched, _ = check.play(3.4, *(a for i in range(4) for a in ("--hold", f"e@{i * 0.6 + 0.7}-{i * 0.6 + 0.8}")), watch=[RESULT, "=#scene.find_all('Map')", "=scene.find('End').active"], change=place("0, 0, 17.4", tour))
        result, maps, ended = watched.values()
        if result["taken"] != 3 or not result["over"] or maps != 0 or not ended:
            check.fail(f"out with the maps: {watched}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
