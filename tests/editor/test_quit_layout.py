#!/usr/bin/env python3
"""Quitting in Fullscreen Panel or Focus Mode keeps the whole layout for the next start (D-156, polish 6.4).

    test_quit_layout.py EDITOR REPO_DIR

For each mode: a first start writes the settings (into a folder of the test's own, --settings-dir), a second turns
the mode on and quits, and a third checks that the whole layout is back. "window": the same for a panel in a
window of its own (D-241). "designer" and "hub" (D-389): quitting with the UI Designer showing, and opening the project
from the Project Hub, both start in the Scene view. Needs a GPU and a window server.
"""

import os
import shutil
import subprocess
import sys
import tempfile


def run(editor: str, project: str, settings: str, *args: str) -> subprocess.CompletedProcess:
    return subprocess.run([editor, "--project", project, "--settings-dir", settings, "--size", "1440x900", *args],
                          capture_output=True, text=True, timeout=120, errors="replace")


def main(editor: str, repo: str) -> int:
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        project = os.path.join(tmp, "Sandbox")
        shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project,
                        ignore=shutil.ignore_patterns(".ayana", "build", "bin", "obj"))
        for mode in ("fullscreen", "focus", "window", "designer", "hub", "none"):
            settings = os.path.join(tmp, "settings-" + mode)
            stages = [("first start", ("--frames", "20"))]
            if mode not in ("hub", "none"):
                stages.append((mode, ("--debug-quit-layout", mode)))
            check = {"window": ("window-check",), "hub": ("hub-check", "--hub")}.get(mode, ("check",))
            stages.append(("next start", ("--debug-quit-layout", *check)))
            for name, args in stages:
                result = run(editor, project, settings, *args)
                out = result.stdout + result.stderr
                summary = [l for l in out.splitlines() if "checks '" in l or "check failed" in l]
                print(f"[{mode}] {name}: exit {result.returncode}")
                for line in summary:
                    print("    " + line)
                if result.returncode != 0:
                    failed.append(f"{mode}, {name}: exit {result.returncode}")
                    print(out[-3000:])
                    break
    for f in failed:
        print("FAILED: " + f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
