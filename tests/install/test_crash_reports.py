#!/usr/bin/env python3
"""A crash leaves a readable report, and still ends the program as a crash (D-204).

    test_crash_reports.py PLAYER PROJECT [--editor EDITOR]
"""

import glob
import os
import subprocess
import sys
import tempfile


def check(program: str, how: str, args: list, crashes: str, want: list) -> None:
    r = subprocess.run([program, *args, "--debug-crash", how], capture_output=True, text=True, timeout=120)
    name = f"{os.path.basename(program)} {how}"
    if r.returncode == 0:
        raise SystemExit(f"FAILED: {name}: the program ended normally")
    reports = glob.glob(os.path.join(crashes, "crash-*.txt"))
    if len(reports) != 1:
        raise SystemExit(f"FAILED: {name}: {len(reports)} reports in {crashes}\n{r.stderr[-2000:]}")
    with open(reports[0], encoding="utf-8", errors="replace") as f:
        text = f.read()
    for part in ["Crash: ", "\nStack", "\nLast log lines", *want]:
        if part not in text:
            raise SystemExit(f"FAILED: {name}: no '{part}' in the report:\n{text[:4000]}")
    stack = text.split("\nStack", 1)[1].split("\nLast log lines", 1)[0].strip().splitlines()
    if len(stack) < 4:
        raise SystemExit(f"FAILED: {name}: a stack of {len(stack) - 1} frames:\n{text[:4000]}")
    if os.name == "nt" and not glob.glob(os.path.join(crashes, "crash-*.dmp")):
        raise SystemExit(f"FAILED: {name}: no minidump")
    print(name, "ok")


def main(player: str, project: str, editor: str) -> int:
    with tempfile.TemporaryDirectory() as tmp:
        for how in ("segv", "abort", "assert", "exception"):
            folder = os.path.join(tmp, how, "Crashes")
            os.makedirs(os.path.dirname(folder))
            want = ["Asset database"] + (["crashing on purpose"] if how == "assert" else [])
            check(player, how, ["--headless", "--project", project, "--crash-dir", folder], folder, want)
        if editor:
            settings = os.path.join(tmp, "settings")
            args = ["--settings-dir", settings, "--project", project]
            check(editor, "segv", args, os.path.join(settings, "Crashes"), ["Ayana Editor"])
            r = subprocess.run([editor, *args, "--frames", "5"], capture_output=True, text=True, timeout=120)
            if "Ayana crashed last time" not in r.stdout + r.stderr:
                raise SystemExit(f"FAILED: the next start doesn't mention the report:\n{(r.stdout + r.stderr)[-3000:]}")
            print("the next start mentions it ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[4] if "--editor" in sys.argv else ""))
