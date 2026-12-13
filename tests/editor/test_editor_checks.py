#!/usr/bin/env python3
"""The 2D editing checks end to end: --debug-lighting, -effects, -shadows, -water, -colliders and -paint, each on a
copy of the Sandbox, with their result lines checked (they only log what they saw).

    test_editor_checks.py EDITOR REPO_DIR [CHECK...]

Needs a GPU and a window server (the editor is real), so it carries the "gpu" label. Particle counts depend on frame
times, so lines with them are matched by pattern; tile and water results are exact.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

# check -> (frames, the patterns its "<check>: " lines must match, in any order). Frames as in each check's comment.
CHECKS = {
    "lighting": (90, [
        r"1 undo step\(s\) added, particles \d+",
        r"after 40 more frames of preview, 1 step\(s\) added, particles [1-9]\d*, lights 1, lit true",
        r"Unlit -> lit false",
        r"Lit -> lit true",
        r"undo -> lamp gone true, lights 0, lit false",
        r"redo -> lights 1, particles \d+, shadow rows [1-9]\d*",
    ]),
    "effects": (140, [
        r"created 'Fire', 1 undo step\(s\) 'Create Fire', particles [1-9]\d*",
        r"Start From -> 'Start From Explosion', loop false, burst 60, particles \d+",
        r"paused -> particles \d+ \(held true\), 2 undo step\(s\) in all",
        r"playing again -> particles \d+ \(fading\)",
        r"Restart -> particles [1-9]\d*",
        r"undo -> loop true \(Fire again\)",
        r"undo -> gone true",
        r"redo -> Fire back true",
    ]),
    "shadows": (110, [
        r"drag -> .+, 1 step\(s\) \"Edit Shadow Shape\"",
        r"double-click -> 4 point\(s\), \"Add Shadow Point\"",
        r"Delete -> 3 point\(s\), object kept true, \"Delete Shadow Point\"",
        r"three undos -> \(-1\.00, -1\.00\) \(1\.00, -1\.00\) \(0\.00, 1\.00\)",
        r"shadow rows [1-9]\d*",
    ]),
    "water": (100, [
        r"1 step\(s\) \"Add Pond\", 1 surface\(s\), band 3\.00, waterline 0\.00",
        r"undo -> pond false, 0 surface\(s\)",
        r"redo -> pond true, 1 surface\(s\)",
    ]),
    "colliders": (120, [
        r"drag -> size (?P<size>[\d.]+ x 1\.00), offset (?P<offset>[\d.]+) 0\.00, 1 step\(s\) \"Edit Collider\"",
        r"undo -> size 2\.00 x 1\.00, offset 0\.00",
        r"redo -> size (?P<size>[\d.]+ x 1\.00), offset (?P<offset>[\d.]+)$",
    ]),
    "paint": (60, [
        r"brush row y=5 -> 13 13 13 13 13 13 13",
        r"rect \(5\.\.7, 3\.\.5\) corners 6 6 6 6",
        r"erased \(0,2\) = -1 \(was platform 9\)",
        r"fill dirt -> sand: \(-9,-3\) = 7, \(10,-2\) = 7, grass \(0,-1\) = 0",
        r"picked tile 13, tool 1",
    ]),
}


def run_check(editor: str, repo: str, tmp: str, name: str) -> list:
    frames, patterns = CHECKS[name]
    project = os.path.join(tmp, name)
    shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project,
                    ignore=lambda d, names: [n for n in names if n == "Library"])
    result = subprocess.run([editor, "--project", project, "--debug-" + name, "--frames", str(frames),
                             "--size", "1440x900"], capture_output=True, text=True, timeout=180, errors="replace")
    prefix = name + ": "
    found = [l.split(prefix, 1)[1].rstrip() for l in (result.stdout + result.stderr).splitlines() if prefix in l]
    failed = []
    if result.returncode != 0:
        failed.append(f"{name}: the editor exited with {result.returncode}")
    groups = {}
    for pattern in patterns:
        match = next((m for m in (re.search(pattern, l) for l in found) if m), None)
        if not match:
            failed.append(f"{name}: expected /{pattern}/ in {found}")
            continue
        for key, value in match.groupdict().items():  # a named group must read the same everywhere (redo == drag)
            if groups.setdefault(key, value) != value:
                failed.append(f"{name}: {key} was {groups[key]}, then {value}")
    print(f"{name}: {len(found)} result line(s), {'ok' if not failed else 'FAILED'}")
    return failed


def main(editor: str, repo: str, names: list) -> int:
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        for name in names or list(CHECKS):
            failed += run_check(editor, repo, tmp, name)
    for f in failed:
        print("FAILED:", f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3:]))
