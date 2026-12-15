#!/usr/bin/env python3
"""The C# platformer template plays like the Lua Sandbox (D-063).

    test_platformer_cs.py PLAYER REPO_ROOT [--aot]

Builds both projects in a temporary folder (the Sandbox, and the Sandbox with the samples/PlatformerCS overlay,
as the Hub does), plays both headless with the same input, and requires the same score (read from the HUD digits),
the same coins left, the same restarts and the same player position (to float tolerance). --aot also runs the C#
project compiled with NativeAOT. The Lua scripts and the scenes come from git HEAD when available, so local
experiments with the sample don't break the comparison.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile

INPUT = ["--max-seconds", "10", "--seed", "1", "--hold", "d@0.2-8", "--hold", "space@1.0-1.1",
         "--hold", "space@2.6-2.7", "--hold", "space@4.2-4.3"]
WATCH = ["--watch", "Digit 1.SpriteRenderer.firstFrame", "--watch", "Digit 2.SpriteRenderer.firstFrame",
         "--watch", "Digit 3.SpriteRenderer.firstFrame", "--watch", '=#scene.find_all("Collectible")',
         "--watch", "Player.position"]


def copy_project(src: str, dst: str, repo: str) -> None:
    shutil.copytree(src, dst, ignore=lambda d, names: [n for n in names if n.startswith(".") or
                                                       (d == src and n == "Library")])
    # Committed Lua scripts and scenes, when git is there.
    for folder, suffix in (("Scripts", ".lua"), ("Scenes", ".scene")):
        for name in os.listdir(os.path.join(dst, "Assets", folder)):
            if not name.endswith(suffix):
                continue
            rel = os.path.relpath(os.path.join(src, "Assets", folder, name), repo).replace("\\", "/")
            r = subprocess.run(["git", "-C", repo, "show", f"HEAD:{rel}"], capture_output=True)
            if r.returncode == 0:
                with open(os.path.join(dst, "Assets", folder, name), "wb") as f:
                    f.write(r.stdout)


def apply_overlay(overlay: str, dst: str) -> None:
    for root, dirs, files in os.walk(overlay):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for name in files:
            rel = os.path.relpath(os.path.join(root, name), overlay)
            if rel == "remove.txt" or name.startswith("."):
                continue
            os.makedirs(os.path.dirname(os.path.join(dst, rel)), exist_ok=True)
            shutil.copyfile(os.path.join(root, name), os.path.join(dst, rel))
    with open(os.path.join(overlay, "remove.txt"), encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                for p in (os.path.join(dst, line), os.path.join(dst, line) + ".meta"):
                    if os.path.exists(p):
                        os.remove(p)


def play(player: str, project: str, extra: list) -> dict:
    r = subprocess.run([player, "--headless", "--project", project, *INPUT, *WATCH, "--report", "json", *extra],
                       capture_output=True, text=True, timeout=900)
    if r.returncode != 0:
        print(r.stdout[-4000:], r.stderr[-4000:])
        raise SystemExit(f"{project}: exit {r.returncode}")
    return json.loads(r.stdout)


def summary(report: dict) -> dict:
    w = report["watch"]
    score = w["Digit 1.SpriteRenderer.firstFrame"] * 100 + w["Digit 2.SpriteRenderer.firstFrame"] * 10 + \
        w["Digit 3.SpriteRenderer.firstFrame"]
    return {"score": score, "coins": w['=#scene.find_all("Collectible")'], "restarts": report["restarts"],
            "position": w["Player.position"], "errors": report["errors"]}


def same(a: dict, b: dict) -> bool:
    close = all(abs(x - y) < 0.05 for x, y in zip(a["position"], b["position"]))
    return close and all(a[k] == b[k] for k in ("score", "coins", "restarts", "errors"))


def main(player: str, repo: str, aot: bool) -> int:
    with tempfile.TemporaryDirectory() as tmp:
        lua, cs = os.path.join(tmp, "Lua"), os.path.join(tmp, "CSharp")
        sandbox = os.path.join(repo, "samples", "Sandbox")
        copy_project(sandbox, lua, repo)
        copy_project(sandbox, cs, repo)
        apply_overlay(os.path.join(repo, "samples", "PlatformerCS"), cs)
        lua_run = summary(play(player, lua, []))
        cs_run = summary(play(player, cs, ["--build-scripts", "--csharp", "jit"]))
        print("Lua:", lua_run)
        print("C# :", cs_run)
        failed = []
        if lua_run["score"] == 0:
            failed.append("the input sequence should score (it collects coins)")
        if not same(lua_run, cs_run):
            failed.append("the C# platformer plays differently from the Lua one")
        if aot:
            aot_run = summary(play(player, cs, ["--build-scripts", "--csharp", "aot"]))
            print("AOT:", aot_run)
            if not same(cs_run, aot_run):
                failed.append("NativeAOT plays differently from JIT")
        for f in failed:
            print("FAILED:", f)
        return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], "--aot" in sys.argv[3:]))
