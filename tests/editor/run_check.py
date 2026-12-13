#!/usr/bin/env python3
"""Runs one scripted editor check (`ayana-editor --debug-<name>`, D-153) on a copy of a project.

The check passes when the editor exits with code 0, every check(...) held, and nothing logged an error.

Usage: run_check.py <ayana-editor> <project folder | -> <check name> [setup...] [editor args...]

Setup options, applied to the copy before the editor starts:
  --add SRC DEST     copy the file SRC to DEST in the project copy
  --append SRC DEST  append the text of SRC to DEST in the project copy (after a blank line)
Editor args may use {tmp} for an empty scratch folder. With "-" as the project, no project is opened (the Hub).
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
    editor, project_arg, name = sys.argv[1], sys.argv[2], sys.argv[3]
    rest = sys.argv[4:]
    with tempfile.TemporaryDirectory(prefix=f"ayana-check-{name}-") as tmp:
        scratch = Path(tmp) / "scratch"
        scratch.mkdir()
        cmd = [editor]
        copy = None
        if project_arg != "-":
            project = Path(project_arg)
            copy = Path(tmp) / project.name
            shutil.copytree(project, copy, ignore=SKIP)
            cmd += ["--project", str(copy)]
        while rest and rest[0] in ("--add", "--append"):
            option, src, dest = rest[0], Path(rest[1]), rest[2]
            rest = rest[3:]
            if copy is None:
                print(f"{option} needs a project")
                return 2
            target = copy / dest
            target.parent.mkdir(parents=True, exist_ok=True)
            if option == "--add":
                shutil.copyfile(src, target)
            else:
                with open(target, "a", encoding="utf-8") as f:
                    f.write("\n" + src.read_text(encoding="utf-8"))
        cmd += [f"--debug-{name}", *(a.replace("{tmp}", str(scratch)) for a in rest)]
        print("$", " ".join(cmd), flush=True)
        try:
            run = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600,
                                 errors="replace")
        except subprocess.TimeoutExpired as e:
            out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
            print(out[-6000:], "\ncheck timed out")
            return 1
        lines = run.stdout.splitlines()
        report = [l for l in lines if "check failed" in l or "error logged" in l or "checks '" in l or l.startswith("  - ")]
        print("\n".join(lines[-40:] if run.returncode != 0 else report))
        if run.returncode == 0 and not any("checks '" in l and "all 0 passed" not in l for l in lines):
            print("the editor checked nothing: is the check converted (D-153)?")
            return 1
        return 0 if run.returncode == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
