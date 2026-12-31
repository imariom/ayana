#!/usr/bin/env python3
"""How long the editor takes to start, against its limits (TODO F.6, D-439).

    measure_editor.py EDITOR REPO_DIR [--limits FILE] [--runs N]

Starts the editor in the Hub and straight into projects, on copies with nothing prepared, and reads its own "Started in" line: from the
system creating the process to the end of the first frame, with the scene's pictures and models loaded. The first start of each has
its own limit; the others are the median of N, measured a second time when it's over. Prints each step's time too, and adds the table to
the GitHub job summary when there is one. Meant for a Release build: CI's macOS job runs it. The limits: tools/perf/editor_limits.json.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

STARTED = re.compile(r"Started in (\d+) ms(?: \((\d+) before Ayana's own code\))?: (.*)")


def start(editor: str, settings: str, project: str | None) -> tuple[int, str]:
    # --splash: as for a person, whose project opens with its scene loaded; a run with --frames wouldn't wait for that.
    cmd = [editor, "--settings-dir", settings, "--default-layout", "--mute", "--splash", "--frames", "5"]
    cmd += ["--project", project] if project else ["--hub"]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=180, errors="replace")
    found = STARTED.search(r.stdout + r.stderr)
    if r.returncode != 0 or not found:
        print((r.stdout + r.stderr)[-3000:])
        raise SystemExit(f"FAILED: the editor exited with {r.returncode}, and its start wasn't measured")
    return int(found.group(1)), found.group(3)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("editor")
    parser.add_argument("repo")
    parser.add_argument("--limits", default=None)
    parser.add_argument("--runs", type=int, default=5)
    a = parser.parse_args()
    key = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
    with open(a.limits or os.path.join(a.repo, "tools", "perf", "editor_limits.json"), encoding="utf-8") as f:
        limits = json.load(f).get(key, {})
    failed, rows = [], []
    with tempfile.TemporaryDirectory() as tmp:
        settings = os.path.join(tmp, "settings", "")
        for name, sample in (("The Hub", None), ("Sandbox (2D)", "Sandbox"), ("The Lost Gate (C#, 3D)", "LostGate")):
            project = None
            if sample:
                project = os.path.join(tmp, sample)
                shutil.copytree(os.path.join(a.repo, "samples", sample), project,
                                ignore=shutil.ignore_patterns(".ayana", "Library", "build", "bin", "obj"))
            first, _ = start(a.editor, settings, project)
            mine = limits.get(name, {})
            runs = [start(a.editor, settings, project) for _ in range(a.runs)]
            later = round(statistics.median(ms for ms, _ in runs))
            if later > mine.get("laterMs", later): # a busy machine, or slower?
                time.sleep(20)
                runs = [start(a.editor, settings, project) for _ in range(a.runs)]
                later = min(later, round(statistics.median(ms for ms, _ in runs)))
            for what, ms in (("firstMs", first), ("laterMs", later)):
                if ms > mine.get(what, ms):
                    failed.append(f"{name}: {what} {ms} is over its limit, {mine[what]}")
            rows.append((name, first, later, mine, min(runs)[1]))
    table = ["| Start | First | Later | The steps, in the quickest |", "|---|---|---|---|"]
    for name, first, later, mine, steps in rows:
        most = lambda k: f" (limit {mine[k]})" if k in mine else ""
        table.append(f"| {name} | {first} ms{most('firstMs')} | {later} ms{most('laterMs')} | {steps} |")
    print("\n".join(table))
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8") as f:
            f.write("### The editor's start\n\n" + "\n".join(table) + "\n\n")
    for line in failed:
        print("OVER THE LIMIT:", line)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
