#!/usr/bin/env python3
"""Game UI drawn by the player (polish 3.2, D-102): a Sandbox copy with a canvas (ui_overlay.scene.part), one
screenshot, and pixels checked where the panel, the fill bar and the text are. Needs a GPU (label gpu).

    test_ui_render.py PLAYER REPO_DIR
"""

import math
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pngread import read_png  # noqa: E402


def main(player, repo):
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory() as tmp:
        project = os.path.join(tmp, "Sandbox")
        shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project,
                        ignore=lambda d, n: [x for x in n if x == "Library"])
        fonts = os.path.join(project, "Assets", "Fonts")
        os.makedirs(fonts, exist_ok=True)
        shutil.copy(os.path.join(repo, "editor", "assets", "fonts", "Inter-Regular.ttf"), fonts)
        with open(os.path.join(project, "Assets", "Scenes", "Main.scene"), "a", encoding="utf-8") as f:
            f.write("\n" + open(os.path.join(here, "ui_overlay.scene.part"), encoding="utf-8").read())
        # The Play button's On Click handler.
        with open(os.path.join(project, "Assets", "Scripts", "ui_clicks.lua"), "w", encoding="utf-8") as f:
            f.write("function count(self, sender)\n  game.state.clicks = (game.state.clicks or 0) + 1\nend\n")
        shot = os.path.join(tmp, "ui.png")
        r = subprocess.run([player, "--project", project, "--frames", "10", "--screenshot", shot],
                           capture_output=True, text=True, timeout=120)
        if r.returncode != 0 or not os.path.exists(shot):
            print(r.stdout[-3000:], r.stderr[-3000:])
            return 1
        w, h, px = read_png(shot)
        s = math.exp((math.log(w / 1920) + math.log(h / 1080)) / 2)  # the canvas's scale (match 0.5)
        failed = []

        def check(name, x, y, ok):
            c = px(int(x), int(y))
            if not ok(c):
                failed.append(f"{name} at ({int(x)}, {int(y)}) is {c}")

        # The panel: dark and translucent, top-left at (40, 40), 620 x 220; text starts 24 in.
        check("panel", (40 + 600) * s, (40 + 200) * s, lambda c: max(c) < 90)
        # The bar: anchored to the bottom center, 600 x 32, 40 up; filled 65% from the left.
        bar_y = h - (40 + 16) * s
        check("bar (filled)", w / 2 - 250 * s, bar_y, lambda c: c[0] > 180 and c[1] < 90 and c[2] < 100)
        check("bar (empty part)", w / 2 + 250 * s, bar_y, lambda c: not (c[0] > 180 and c[1] < 90))
        # Yellow text in the panel's top line.
        yellow = 0
        for y in range(int((40 + 24) * s), int((40 + 24 + 50) * s)):
            for x in range(int((40 + 24) * s), int((40 + 330) * s), 2):
                r_, g, b = px(x, y)
                yellow += r_ > 200 and g > 170 and b < 140
        if yellow < 200:
            failed.append(f"the title's yellow text: {yellow} pixels")
        for f in failed:
            print("FAILED:", f)
        print(f"{w}x{h}, scale {s:.3f}, title pixels {yellow}")
        return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
