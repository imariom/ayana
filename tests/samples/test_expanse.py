#!/usr/bin/env python3
"""The Expanse sample (TODO 4.13, D-288): its files are what tools/samples/gen_expanse.py writes, and played headless
for a few seconds its world streams cells in around the flying camera, without an error.

    test_expanse.py PLAYER REPO_DIR
"""

import os
import re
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
    sample = os.path.join(repo, "samples", "Expanse")
    with tempfile.TemporaryDirectory(prefix="ayana-expanse-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_expanse.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_EXPANSE_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Expanse/{rel} isn't what gen_expanse.py writes: run it again")
        project = os.path.join(tmp, "Expanse")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "4", "--frame-stats", os.path.join(tmp, "s.json")],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        m = re.search(r"World streaming: (\d+) cells in", log)
        if not m or int(m.group(1)) < 4:
            raise SystemExit(f"FAILED: no cells streamed in\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
