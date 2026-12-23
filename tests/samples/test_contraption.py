#!/usr/bin/env python3
"""The Contraption sample (TODO 5.13, D-364): its files are what tools/samples/gen_contraption.py writes, and played headless
the ball finds its way through every joint to the end, without an error.

    test_contraption.py PLAYER REPO_DIR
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
    sample = os.path.join(repo, "samples", "Contraption")
    with tempfile.TemporaryDirectory(prefix="ayana-contraption-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_contraption.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_CONTRAPTION_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Contraption/{rel} isn't what gen_contraption.py writes: run it again")
        project = os.path.join(tmp, "Contraption")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "30"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if "The ball is through" not in log:
            raise SystemExit(f"FAILED: the ball didn't get to the end in 30 seconds\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
