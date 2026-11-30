#!/usr/bin/env python3
"""Game UI in headless runs (polish 3.7, D-107): a Sandbox copy with ui_overlay.scene.part, clicked with --click
(by name and by screen pixels), its buttons' state read back with --watch. No GPU.

    test_ui_headless.py PLAYER REPO_DIR
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile


def main(player, repo):
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory() as tmp:
        project = os.path.join(tmp, "Sandbox")
        shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project, ignore=lambda d, n: [x for x in n if x == "Library"])
        with open(os.path.join(project, "Assets", "Scenes", "Main.scene"), "a", encoding="utf-8") as f:
            f.write("\n" + open(os.path.join(here, "ui_overlay.scene.part"), encoding="utf-8").read())

        def run(*extra):
            r = subprocess.run([player, "--headless", "--project", project, "--max-seconds", "1", "--report", "json", *extra],
                               capture_output=True, text=True, timeout=120)
            if not r.stdout.strip():
                print(r.stderr[-3000:])
                raise SystemExit("no report")
            return json.loads(r.stdout)

        watch = ["--watch", "=scene.find('Play Button').UiButton.focused",
                 "--watch", "Play Button.UiRect.screenRect", "--watch", "Coin Row.UiRect.rect"]
        failed = []
        # 1920 x 1080: the button's right edge 40 in from the right, 140 down.
        r = run("--click", "Play Button@0.5", *watch)
        w = r["watch"]
        if w["=scene.find('Play Button').UiButton.focused"] is not True:
            failed.append(f"clicking the button by name should focus it: {w}")
        # Laid out at the default 1920 x 1080: 40 in from the right, 140 down.
        rect = w["Play Button.UiRect.screenRect"]
        if [round(rect[k]) for k in "xyzw"] != [1600, 140, 280, 72]:
            failed.append(f"the button's rectangle: {rect}")
        # A click on empty space afterwards takes the focus away.
        r = run("--click", "Play Button@0.3", "--click", "960,700@0.6", *watch)
        if r["watch"]["=scene.find('Play Button').UiButton.focused"] is not False:
            failed.append(f"a click elsewhere should take the focus away: {r['watch']}")
        # Fit Content: the coin row is as wide as its padding, two 48 coins, the label and the spacing.
        row = r["watch"]["Coin Row.UiRect.rect"]
        width = row["z"] if isinstance(row, dict) else row[2]
        if abs(width - (12 + 48 + 12 + 48 + 12 + 160 + 12)) > 0.01:
            failed.append(f"the coin row's width: {row}")
        # Bad specs and unknown elements.
        bad = subprocess.run([player, "--headless", "--project", project, "--click", "nowhere"], capture_output=True, text=True)
        if bad.returncode != 2:
            failed.append("a --click without @ should be refused")
        r = run("--click", "Nobody@0.2")
        if not any("no UI element named 'Nobody'" in e["message"] for e in r["log"]):
            failed.append("an unknown element should be reported")
        if r["errors"]:
            failed.append(f"errors: {r['errors']}")
        for f in failed:
            print("FAILED:", f)
        return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
