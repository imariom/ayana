#!/usr/bin/env python3
"""The editor's first run on a clean account (D-087; polish 6.6, D-158).

    test_first_run.py EDITOR

An empty settings folder (--settings-dir) and projects folder (--projects-dir) stand in for a new account. The
first start copies Emberwood into the projects folder, builds its C# and opens it, and remembers it as a recent
project. The second start shows the Project Hub and copies nothing. Needs .NET (the template is C#) and a GPU.
"""

import os
import subprocess
import sys
import tempfile


def start(editor: str, settings: str, projects: str) -> str:
    result = subprocess.run([editor, "--settings-dir", settings, "--projects-dir", projects, "--frames", "240",
                             "--size", "1440x900"], capture_output=True, text=True, timeout=300, errors="replace")
    out = result.stdout + result.stderr
    if result.returncode != 0:
        print(out[-3000:])
        raise RuntimeError(f"the editor exited with {result.returncode}")
    return out


def main(editor: str) -> int:
    failed = []

    def expect(ok: bool, what: str) -> None:
        print(("ok      " if ok else "FAILED  ") + what)
        if not ok:
            failed.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        settings = os.path.join(tmp, "settings")
        projects = os.path.join(tmp, "Ayana Projects")
        emberwood = os.path.join(projects, "Emberwood")
        first = start(editor, settings, projects)
        errors = [l for l in first.splitlines() if " ERROR " in l]
        expect(os.path.exists(os.path.join(emberwood, "project.ayana")), "the first start copies Emberwood")
        expect("Opened project Emberwood" in first and "Opened Scenes/Village.scene" in first,
               "and opens it at the Village")
        expect("C# scripts built" in first, "and builds its C# scripts")
        expect(not errors, f"with no errors {errors[:3]}")
        recent = os.path.join(settings, "recent-projects.txt")
        expect(os.path.exists(recent) and "Emberwood" in open(recent, encoding="utf-8").read(),
               "and remembers it as a recent project")
        second = start(editor, settings, projects)
        expect("Created project" not in second and "Opened project" not in second,
               "the second start opens the Hub and copies nothing")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
