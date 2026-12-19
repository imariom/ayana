#!/usr/bin/env python3
"""The Boulders sample (TODO 4.14, D-289): its files are what tools/samples/gen_boulders.py writes, and played headless
for a few seconds its 900 rocks load and the camera glides, without an error.

    test_boulders.py PLAYER REPO_DIR
"""

import os
import shutil
import subprocess
import sys
import tempfile


def same(a: str, b: str) -> bool:
    """Whether two text files say the same, whatever their line endings (a Windows checkout may have CRLF)."""
    if not os.path.exists(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        return fa.read().replace(b"\r\n", b"\n") == fb.read().replace(b"\r\n", b"\n")


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Boulders")
    with tempfile.TemporaryDirectory(prefix="ayana-boulders-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_boulders.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_BOULDERS_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Boulders/{rel} isn't what gen_boulders.py writes: run it again")
        project = os.path.join(tmp, "Boulders")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "3"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
