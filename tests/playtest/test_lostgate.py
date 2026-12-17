#!/usr/bin/env python3
"""The Lost Gate sample (TODO 2.12, D-256), headless.

    test_lostgate.py PLAYER REPO_DIR

1. The whole game: on a copy with lostgate/Pilot.cs in it, the pilot walks, jumps and rides the floating stones to all five star
   shards and through the gate, twice, with the same result.
2. The keys: Enter presses Start, W walks ahead, Space jumps, and Escape opens the pause menu.
3. The stream: walking into it brings the explorer back to dry ground.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile

PILOT = """
entity 0000000000000000000000000000face {
  EntityInfo { name "Pilot" }
  Scripts { entries [ { id 0000000000000000000000000000fade language CSharp path "" className "Pilot" enabled true properties [] } ] }
}
"""


def play(player: str, project: str, extra: list) -> dict:
    out = os.path.join(project, "report.json")
    r = subprocess.run([player, "--headless", "--project", project, "--build-scripts", "--seed", "1", "--report-file", out, *extra],
                       capture_output=True, text=True, timeout=900)
    if not os.path.exists(out):
        print(r.stdout[-4000:], r.stderr[-4000:])
        raise SystemExit(f"{project}: no report (exit {r.returncode})")
    with open(out, encoding="utf-8") as f:
        report = json.load(f)
    os.remove(out)
    return report


def main(player: str, repo: str) -> int:
    failed = []
    start = ["--hold", "enter@0.1-0.2"]
    place = ["--watch", "Explorer.position", "--watch", "Title Screen.active", "--watch", "Pause Menu.active", "--watch", "Win Menu.active"]
    with tempfile.TemporaryDirectory() as tmp:
        game = os.path.join(tmp, "game")
        shutil.copytree(os.path.join(repo, "samples", "LostGate"), game,
                        ignore=lambda d, names: [n for n in names if n == "Library" or n.endswith(".sln") or n.startswith(".")])
        walk = play(player, game, ["--max-seconds", "2.5", *start, "--hold", "w@0.5-2.5", *place])
        z = walk["watch"]["Explorer.position"][2]
        if walk["errors"] or walk["watch"]["Title Screen.active"] is not False or not 2.0 < z < 7.0:
            failed.append(f"Enter should start the game and W walk ahead, from z 10.5: {walk['watch']}, {walk['errors']} error(s)")
        jump = play(player, game, ["--max-seconds", "0.95", *start, "--hold", "space@0.5-0.6", *place])
        if jump["watch"]["Explorer.position"][1] < 0.7:
            failed.append(f"Space should jump: {jump['watch']}")
        pause = play(player, game, ["--max-seconds", "1.5", *start, "--hold", "escape@0.8-0.9", *place])
        if pause["watch"]["Pause Menu.active"] is not True:
            failed.append(f"Escape should open the pause menu: {pause['watch']}")
        # To the right, past the small boulder, and into the water: back on the bank it came from.
        wet = play(player, game, ["--max-seconds", "6", *start, "--hold", "s@0.4-0.9", "--hold", "d@0.9-3.6", *place, "--watch", "Note Text.UiText.text"])
        if "Cold!" not in wet["watch"]["Note Text.UiText.text"] or wet["watch"]["Explorer.position"][1] < -0.6:
            failed.append(f"the stream should bring the explorer back: {wet['watch']}")
        print("keys:", walk["watch"]["Explorer.position"], jump["watch"]["Explorer.position"], wet["watch"]["Explorer.position"])

        shutil.copy(os.path.join(repo, "tests", "playtest", "lostgate", "Pilot.cs"), os.path.join(game, "Assets", "Scripts"))
        with open(os.path.join(game, "Assets", "Scenes", "Forest.scene"), "a", encoding="utf-8", newline="\n") as f:
            f.write(PILOT)
        runs = [play(player, game, ["--max-seconds", "90", *start, *place]) for _ in range(2)]
        said = [[e["message"] for e in r["log"] if e["message"].startswith(("pilot:", "Star shard", "The gate"))] for r in runs]
        if runs[0]["errors"]:
            failed.append(f"the whole game logged {runs[0]['errors']} error(s): " + " | ".join(e["message"] for e in runs[0]["log"] if e.get("level") == "error"))
        if not any(m.startswith("The gate is found") for m in said[0]) or runs[0]["watch"]["Win Menu.active"] is not True:
            failed.append("the pilot should win: " + " | ".join(said[0][-4:]))
        if said[0] != said[1]:
            failed.append("two runs differ: " + " | ".join(f"{a} / {b}" for a, b in zip(*said) if a != b))
        print("whole game:", said[0][-1] if said[0] else "nothing said")
    for f in failed:
        print("FAILED:", f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
