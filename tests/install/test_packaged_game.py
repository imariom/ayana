#!/usr/bin/env python3
"""A packaged game runs on its own (D-207).

    test_packaged_game.py AYANA_BUILD SOURCE_DIR BUILD_DIR LANGUAGES [--window]

Packages Meadow Dash in each language (lua,csharp,cpp), deletes the project, moves the game and plays it headless. On
macOS it can't read Ayana's source and build folders, the .NET SDK or Homebrew while it plays (sandbox-exec).
--window also draws a few frames and checks the screenshot isn't blank. Last, the tilemaps gameplay case packaged: its
terrains (the rules in a picture's .meta file) paint the same tiles as when it's played from source.
"""

import json
import os
import shutil
import subprocess
import sys

# On Windows a program that has just ended can stay locked for a moment, and a folder that can't be removed yet mustn't
# fail a test that passed.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gameplay"))
from run_parity import scratch_dir  # noqa: E402


def run(args: list, **kw) -> subprocess.CompletedProcess:
    r = subprocess.run(args, capture_output=True, text=True, timeout=900, **kw)
    if r.returncode != 0:
        raise SystemExit(f"FAILED: {args}: exit {r.returncode}\n{r.stdout[-3000:]}\n{r.stderr[-3000:]}")
    return r


def main(builder: str, source: str, build: str, languages: str, window: bool) -> int:
    source, build = os.path.realpath(source), os.path.realpath(build)
    mac, exe = sys.platform == "darwin", ".exe" if os.name == "nt" else ""
    prefix = []
    if mac and os.path.exists("/usr/bin/sandbox-exec"):
        hidden = [source, build, "/opt/homebrew", "/usr/local/share/dotnet", os.path.expanduser("~/.dotnet"),
                  os.path.expanduser("~/.nuget")]
        prefix = ["/usr/bin/sandbox-exec", "-p",
                  "(version 1)(allow default)" + "".join(f'(deny file-read-data (subpath "{p}"))' for p in hidden)]
    for language in languages.split(","):
        with scratch_dir("ayana-packaged-") as tmp:
            tmp = os.path.realpath(tmp)
            project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
            run([sys.executable, os.path.join(source, "tools", "samples", "export_sample.py"),
                 os.path.join(source, "samples", "MeadowDash"), language, project])
            run([builder, project, "--output", out])
            run([builder, project, "--output", out])  # again: the first one is replaced
            made = os.listdir(out)
            if len(made) != 1:
                raise SystemExit(f"FAILED: {language}: {made} in the output folder")
            shutil.rmtree(project)
            home = os.path.join(tmp, "Moved Here")
            os.rename(out, home)
            game = os.path.join(home, made[0])
            name = os.path.splitext(made[0])[0] if mac else made[0]
            program = os.path.join(game, "Contents", "MacOS", name) if mac else os.path.join(game, name + exe)
            if mac:
                run(["/usr/bin/codesign", "--verify", "--deep", "--strict", game])
            mine = ["--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")]
            r = run([*prefix, program, "--headless", "--max-seconds", "2", "--report", "json", *mine], cwd=tmp)
            report = json.loads(r.stdout)
            if report["errors"]:
                raise SystemExit(f"FAILED: {language}: {report['errors']} errors\n{r.stderr[-3000:]}")
            if window:
                shot = os.path.join(tmp, "shot.png")
                r = run([*prefix, program, "--frames", "30", "--screenshot", shot, *mine], cwd=tmp)
                if os.path.getsize(shot) < 5000:  # one flat color compresses to much less
                    raise SystemExit(f"FAILED: {language}: the screenshot is blank")
                if "[error]" in (r.stdout + r.stderr).lower():
                    raise SystemExit(f"FAILED: {language}: errors\n{(r.stdout + r.stderr)[-3000:]}")
            print(language, "ok")

    with scratch_dir("ayana-packaged-") as tmp:
        project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
        run([sys.executable, os.path.join(source, "tools", "samples", "export_sample.py"),
             os.path.join(source, "tests", "gameplay", "tilemaps"), "lua", project])
        play = ["--headless", "--max-seconds", "3", "--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")]
        player = os.path.join(os.path.dirname(builder), "ayana-player" + exe)

        def lines(r: subprocess.CompletedProcess) -> list:
            return [s[s.index("parity: "):] for s in (r.stdout + r.stderr).splitlines() if "parity: " in s]
        wanted = lines(run([player, "--project", project, *play]))
        run([builder, project, "--output", out])
        shutil.rmtree(project)
        made = os.listdir(out)[0]
        game = os.path.join(out, made)
        name = os.path.splitext(made)[0] if mac else made
        got = lines(run([os.path.join(game, "Contents", "MacOS", name) if mac else os.path.join(game, name + exe), *play], cwd=tmp))
        if got != wanted or not any("terrain 'Grass'" in s for s in got):
            raise SystemExit(f"FAILED: terrains: packaged {got}, from source {wanted}")
        print("terrains ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:5], "--window" in sys.argv[5:]))
