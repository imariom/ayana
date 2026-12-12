#!/usr/bin/env python3
"""Runs one scripted editor check (`ayana-editor --debug-<name>`, D-153) on a copy of a project.

The check passes when the editor exits with code 0: every check(...) held and nothing logged an error.
Usage: run_check.py <ayana-editor> <project folder> <check name> [--frames N] [extra editor args...]
"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# Folders the editor or the build makes inside a project; a check starts without them.
SKIP = shutil.ignore_patterns(".ayana", "build", "bin", "obj", "*.dll", "*.dylib")


def main() -> int:
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    editor, project, name = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    extra = sys.argv[4:]
    with tempfile.TemporaryDirectory(prefix=f"ayana-check-{name}-") as tmp:
        copy = Path(tmp) / project.name
        shutil.copytree(project, copy, ignore=SKIP)
        cmd = [editor, "--project", str(copy), f"--debug-{name}", *extra]
        print("$", " ".join(cmd), flush=True)
        try:
            run = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
        except subprocess.TimeoutExpired as e:
            out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
            print(out[-6000:], "\ncheck timed out")
            return 1
        lines = run.stdout.splitlines()
        report = [l for l in lines if "check failed" in l or "error logged" in l or "checks '" in l or l.startswith("  - ")]
        print("\n".join(lines[-40:] if run.returncode != 0 else report))
        return 0 if run.returncode == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
