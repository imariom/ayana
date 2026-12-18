#!/usr/bin/env python3
"""The Glade sample (TODO 4.1, D-280): its files are what tools/samples/gen_glade.py writes, and the player draws it
without an error or a warning (a field the scene names that the engine doesn't have is one).

    test_glade.py PLAYER REPO_DIR
"""

import filecmp
import os
import shutil
import subprocess
import sys
import tempfile


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Glade")
    with tempfile.TemporaryDirectory(prefix="ayana-glade-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_glade.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_GLADE_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not filecmp.cmp(os.path.join(made, rel), os.path.join(sample, rel), shallow=False):
                    raise SystemExit(f"FAILED: samples/Glade/{rel} isn't what gen_glade.py writes: run it again")
        project = os.path.join(tmp, "Glade")
        shutil.copytree(sample, project)
        shot = os.path.join(tmp, "shot.png")
        r = subprocess.run([player, "--project", project, "--frames", "30", "--screenshot", shot],
                           capture_output=True, text=True, timeout=120, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if os.path.getsize(shot) < 100_000:  # a lit, blurred meadow compresses to much more
            raise SystemExit("FAILED: the picture is nearly empty")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
