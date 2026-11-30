#!/usr/bin/env python3
"""The Emberwood sample (D-087), headless.

    test_emberwood.py PLAYER REPO_DIR

Each run presses Start on the title screen first (Enter: the Start button has the keyboard focus).

1. Combat: the hero walks north into a wolf and swings; the wolf dies, no errors, and two runs are identical.
   The game UI (D-112): the title screen goes away, the HUD's hearts follow the hero's health, and Escape opens
   the pause menu.
2. Quest: on a copy whose wolves are off and whose shards and shrine are lined up north of the start, walking
   north collects all three embers and lights the shrine (the win message).
3. Assets: the generator (needs Pillow; skipped without it) writes exactly the committed files.
"""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile


def play(player: str, project: str, extra: list) -> dict:
    out = os.path.join(project, "report.json")
    r = subprocess.run([player, "--headless", "--project", project, "--build-scripts", "--seed", "1",
                        "--report-file", out, *extra], capture_output=True, text=True, timeout=900)
    if not os.path.exists(out):
        print(r.stdout[-4000:], r.stderr[-4000:])
        raise SystemExit(f"{project}: no report (exit {r.returncode})")
    with open(out, encoding="utf-8") as f:
        report = json.load(f)
    os.remove(out)
    return report


def copy_sample(repo: str, dst: str) -> None:
    shutil.copytree(os.path.join(repo, "samples", "emberwood"), dst,
                    ignore=lambda d, names: [n for n in names if n == "Library" or n.endswith(".sln") or n.startswith(".")])


def edit_entity(text: str, name: str, position=None, active=None) -> str:
    start = text.index(f'    name "{name}"')
    end = text.index("\n}", start)
    block = text[start:end]
    if position:
        block = re.sub(r"position \([^)]*\)", f"position ({position[0]} {position[1]} 0)", block, count=1)
    if active is not None:
        block = re.sub(r"active (true|false)", f"active {'true' if active else 'false'}", block, count=1)
    return text[:start] + block + text[end:]


def main(player: str, repo: str) -> int:
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        combat = os.path.join(tmp, "combat")
        copy_sample(repo, combat)
        args = ["--max-seconds", "9", "--hold", "enter@0.1-0.2", "--hold", "w@0.5-3.2", "--hold", "escape@8.5-8.6"]
        for t in (2.4, 2.9, 3.4, 3.9, 4.4, 4.9, 5.4, 5.9, 6.4):
            args += ["--hold", f"space@{t}-{t + 0.1:.1f}"]
        args += ["--watch", "Player.position", "--watch", '=#scene.find_all("Enemy")',
                 "--watch", "Title Screen.active", "--watch", "Pause Menu.active", "--watch", "Resume.UiRect.rect"]
        for i in range(1, 6):
            args += ["--watch", f"Heart {i}.UiImage.frame"]
        a = play(player, combat, args)
        b = play(player, combat, args)
        if a["errors"]:
            failed.append(f"combat run logged {a['errors']} error(s)")
        w = a["watch"]
        if w['=#scene.find_all("Enemy")'] != 6:
            failed.append(f"the sword should kill one wolf of 7, left: {w}")
        if w["Title Screen.active"] is not False:
            failed.append(f"Enter should press Start on the title screen: {w}")
        if w["Pause Menu.active"] is not True:
            failed.append(f"Escape should open the pause menu: {w}")
        rect = w["Resume.UiRect.rect"]  # laid out: the menu's column is as wide as drawn (D-116)
        if not isinstance(rect, dict) or rect.get("z", 0) < 100:  # x, y, z (width), w (height)
            failed.append(f"the pause menu's Resume button should be laid out across its panel: {rect}")
        # (The scripts are C#: a watch reads Lua variables only. The hearts show what the hero has left: full
        # ones first.)
        frames = [w[f"Heart {i}.UiImage.frame"] for i in range(1, 6)]
        if frames[0] != 0 or frames != sorted(frames):
            failed.append(f"the HUD's hearts should show the hero's health: {frames}")
        if a["watch"] != b["watch"]:
            failed.append(f"two identical runs differ: {a['watch']} / {b['watch']}")
        print("combat:", a["watch"])

        quest = os.path.join(tmp, "quest")
        copy_sample(repo, quest)
        scene = os.path.join(quest, "Assets", "Scenes", "Village.scene")
        with open(scene, encoding="utf-8") as f:
            text = f.read()
        for i in range(1, 8):
            text = edit_entity(text, f"Wolf {i}", active=False)
        for i, y in enumerate((13.5, 14.8, 16.1), 1):
            text = edit_entity(text, f"Ember Shard {i}", position=(24, y))
        text = edit_entity(text, "Shrine", position=(24, 20.5))
        with open(scene, "w", encoding="utf-8") as f:
            f.write(text)
        q = play(player, quest, ["--max-seconds", "5", "--hold", "enter@0.1-0.2", "--hold", "w@0.5-2.6",
                                 "--watch", '=#scene.find_all("Ember")', "--watch", "Win Menu.active"])
        messages = [e["message"] for e in q["log"]]
        if not any("shrine burns again" in m for m in messages):
            failed.append("the quest run should light the shrine; log: " + " | ".join(messages[-8:]))
        if q["errors"]:
            failed.append(f"quest run logged {q['errors']} error(s)")
        if q["watch"]["Win Menu.active"] is not True:
            failed.append(f"winning should open the end menu: {q['watch']}")
        print("quest:", q["watch"], "won" if any("shrine burns" in m for m in messages) else "not won")

        try:
            import PIL  # noqa: F401
        except ImportError:
            print("assets: Pillow isn't installed; skipping the generator check")
        else:
            out = os.path.join(tmp, "gen")
            subprocess.run([sys.executable, os.path.join(repo, "tools", "emberwood-assets", "build.py"), "--out", out],
                           check=True, timeout=300)
            committed = os.path.join(repo, "samples", "emberwood", "Assets")
            for root, _, files in os.walk(out):
                for name in files:
                    rel = os.path.relpath(os.path.join(root, name), out)
                    with open(os.path.join(root, name), "rb") as f, open(os.path.join(committed, rel), "rb") as g:
                        if f.read() != g.read():
                            failed.append(f"the generator's {rel} differs from the committed file")
            print("assets: checked")

    for f in failed:
        print("FAILED:", f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
