#!/usr/bin/env python3
"""Plays a test of one of the packages in packages/ (TODO 7.4), without a window.

    test_package.py PLAYER REPO_DIR NAME...

NAME is a file here: stats is stats.lua, with what it needs in the folder stats/ (put in Assets) if there's one. A project gets every package,
and an object with a script of that file, beside an empty one named Blank to copy. Its function `test`, which may wait, checks things with `check(true, "what")` and ends with `done()`.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HELP = """
local checked = 0
local function check(ok, what)
    checked += 1
    if not ok then error("not so: " .. what, 2) end
end
local function same(is, want, what)
    local near = type(is) == "number" and type(want) == "number" and math.abs(is - want) < 1e-3
    check(near or is == want, `{what}: {is}, not {want}`)
end
local function done() print("all " .. checked .. " checks passed") game.quit() end
"""


def entity(number: int, name: str, scripts, tag="", parent=0) -> str:
    entries = " ".join(f'{{ id {number:030x}{i:02x} language Lua path "{path}" className "" enabled true properties [ ] }}' for i, path in enumerate(scripts))
    return (f"entity {number:032x} {{\n" + (f"  parent {parent:032x}\n" if parent else "") + f'  EntityInfo {{ name "{name}"' + (f' tag "{tag}"' if tag else "") + " }\n"
            f"  Transform {{ position (0 0 0) rotation (0 0 0 1) scale (1 1 1) }}\n" + (f"  Scripts {{ entries [ {entries} ] }}\n" if scripts else "") + "}\n")


def main(player: str, repo: str, *names: str) -> int:
    for name in names:
        with tempfile.TemporaryDirectory(prefix=f"ayana-package-{name}-") as tmp:
            assets = os.path.join(tmp, "Assets")
            shutil.copytree(os.path.join(repo, "packages"), os.path.join(tmp, "Packages"))
            if os.path.isdir(os.path.join(HERE, name)):
                shutil.copytree(os.path.join(HERE, name), assets)
            os.makedirs(os.path.join(assets, "Scripts"), exist_ok=True)
            os.makedirs(os.path.join(assets, "Scenes"), exist_ok=True)
            with open(os.path.join(HERE, f"{name}.lua"), encoding="utf-8") as fh:
                test = fh.read()
            with open(os.path.join(assets, "Scripts", "test.lua"), "w", encoding="utf-8") as fh:
                fh.write(HELP.replace("\n", " ") + test + "\nfunction on_start(self) run(test, self) end\n")  # on one line, so that an error's line is the file's
            with open(os.path.join(tmp, "project.ayana"), "w", encoding="utf-8") as fh:
                fh.write("name = Test\nstart_scene = Scenes/Main.scene\nlayer.0 = Default\n")
            with open(os.path.join(assets, "Scenes", "Main.scene"), "w", encoding="utf-8") as fh:
                fh.write('ayana-scene 2\nname "Main"\n\n' + entity(1, "Test", ["Scripts/test.lua"]) + entity(2, "Blank", []))
            r = subprocess.run([player, "--project", tmp, "--headless", "--max-seconds", "60", "--report", "json"], capture_output=True, text=True, timeout=200, errors="replace")
            log = [line["message"] for line in json.loads(r.stdout)["log"] if line["level"] != "info" or "checks passed" in line["message"]] if r.stdout.startswith("{") else [r.stdout + r.stderr]
            if r.returncode != 0 or len(log) != 1 or "checks passed" not in log[0]:
                raise SystemExit(f"FAILED: {name}\n" + "\n".join(log))
            print(f"{name}: {log[0]}")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
