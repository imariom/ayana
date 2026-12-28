#!/usr/bin/env python3
"""ayana-build for a computer nobody sits at (TODO 6.9, D-384).

    test_build_automation.py AYANA_BUILD

A small game with a version of its own, zipped, played and reported; the game from the .zip plays too; a script error fails the build; and the GitHub
workflow is written once, in the repository's folder.
"""

import json
import os
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gameplay"))
from run_parity import scratch_dir  # noqa: E402

SYSTEM = {"darwin": "macOS", "win32": "Windows"}.get(sys.platform, "Linux")


def run(*args, code=0, **kw) -> str:
    r = subprocess.run(args, capture_output=True, text=True, timeout=600, errors="replace", **kw)
    if r.returncode != code:
        raise SystemExit(f"FAILED: {args}: exit {r.returncode}, not {code}\n{(r.stdout + r.stderr)[-3000:]}")
    return r.stdout + r.stderr


def check(ok, what):
    if not ok:
        raise SystemExit(f"FAILED: {what}")


def main(builder: str) -> int:
    with scratch_dir("ayana-automation-") as tmp:
        tmp = os.path.realpath(tmp)
        repo = os.path.join(tmp, "repo")
        project, out = os.path.join(repo, "games", "It's É"), os.path.join(tmp, "out")
        os.makedirs(os.path.join(project, "Assets", "Scenes"))

        def write(path: str, text: str):
            with open(os.path.join(project, path), "w", encoding="utf-8") as f:
                f.write(text)
        write("project.ayana", "name = It's É\nstart_scene = Scenes/Main.scene\ngame_version = 0.5\nengine_version = 0.1.0\ngravity = 0 -7\n")
        write("Assets/hello.lua", 'function on_start(self) print("hello from the game") end\n')
        write("Assets/Scenes/Main.scene", 'ayana-scene 2\nname "Main"\nentity 00000000000000000000000000000b01 {\n  EntityInfo { name "One" }\n'
                                          '  Scripts { entries [ { id 7d0a618f8dfe26b122ac33530afe5314 language Lua path "hello.lua" className "" enabled true properties [ ] } ] }\n}\n')
        report = os.path.join(tmp, "reports", "report.json")
        with open(os.path.join(project, "project.ayana"), encoding="utf-8") as f:
            before = f.read()
        run(builder, project, "--output", out, "--version", "1.2-beta", "--zip", "--check", "1", "--report", report)
        with open(report, encoding="utf-8") as f:
            r = json.load(f)
        check(r["ok"] and r["name"] == "It's É" and r["version"] == "1.2-beta" and r["system"] == SYSTEM and r["checkedSeconds"] == 1, r)
        check(sorted(os.listdir(out)) == sorted([os.path.basename(r["game"]), os.path.basename(r["zip"])]), os.listdir(out))
        check(os.path.basename(r["zip"]).endswith(f"-1.2-beta-{SYSTEM}.zip"), r["zip"])
        with open(os.path.join(project, "project.ayana"), encoding="utf-8") as f:
            check(f.read() == before, "the project itself was changed")

        # What's in the .zip is the game, and it plays.
        there = os.path.join(tmp, "there")
        with zipfile.ZipFile(r["zip"]) as z:
            check(z.testzip() is None, "a damaged file in the .zip")
            check(r["zipBytes"] == os.path.getsize(r["zip"]) < r["bytes"], r)
            programs = [i.filename for i in z.infolist() if i.external_attr >> 16 & 0o111]
            names = z.namelist()
        if sys.platform == "win32":
            with zipfile.ZipFile(r["zip"]) as z:
                z.extractall(there)
            program = os.path.join(there, "It's É", "It's É.exe")
        else:  # as the system does it, permissions and all
            os.makedirs(there)
            run(*(["ditto", "-x", "-k"] if sys.platform == "darwin" else [sys.executable, "-c", UNZIP]), r["zip"], there)
            program = os.path.join(there, "It's É.app", "Contents", "MacOS", "Game") if sys.platform == "darwin" else os.path.join(there, "It's É", "It's É")
            check([os.path.basename(p) for p in programs] == [os.path.basename(program)], programs)
        check(len(names) == sum(len(files) for _, _, files in os.walk(there)), names)
        if sys.platform == "darwin":
            run("/usr/bin/codesign", "--verify", "--deep", "--strict", os.path.join(there, "It's É.app"))
            with open(os.path.join(there, "It's É.app", "Contents", "Info.plist"), encoding="utf-8") as f:
                check("<string>1.2-beta</string>" in f.read(), "the version in Info.plist")
        play = ["--headless", "--max-seconds", "1", "--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")]
        check("hello from the game" in run(program, *play), "the game from the .zip")
        print("built, zipped and played ok")

        # A script error, and what isn't a version.
        write("Assets/hello.lua", 'function on_start(self) error("broken on purpose") end\n')
        said = run(builder, project, "--output", out, "--check", "1", "--zip", "--report", report, code=1)
        check("broken on purpose" in said, said)
        with open(report, encoding="utf-8") as f:
            r = json.load(f)
        check(not r["ok"] and "broken on purpose" in r["error"] and r["version"] == "0.5" and r["zip"] == "", r)
        run(builder, project, "--output", out, "--version", "1.0\nname = x", code=1)
        for wrong in (["--check", "0"], ["--check", "x"], ["--setup-ci", "other"], ["--zipp"]):
            run(builder, project, *wrong, code=2)
        print("errors ok")

        # The workflow.
        check("Git" in run(builder, project, "--setup-ci", "github", code=1), "no repository")
        os.makedirs(os.path.join(repo, ".git"))
        run(builder, project, "--setup-ci", "github")
        file = os.path.join(repo, ".github", "workflows", "build-game.yml")
        with open(file, encoding="utf-8") as f:
            text = f.read()
        check('PROJECT: "games/It\'s É"' in text and "@PROJECT@" not in text, text)
        check("already there" in run(builder, project, "--setup-ci", "github", code=1), "it replaced the workflow")
        print("workflow ok")
    return 0


UNZIP = """
import os, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    for i in z.infolist():
        os.chmod(z.extract(i, sys.argv[2]), i.external_attr >> 16 & 0o777)
"""

if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
