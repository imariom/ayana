#!/usr/bin/env python3
"""The Threshold sample (TODO 5.14, D-365): its files are what tools/samples/gen_threshold.py writes, and played headless its
cutscene runs to the end, with its events, without an error.

    test_threshold.py PLAYER REPO_DIR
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
    sample = os.path.join(repo, "samples", "Threshold")
    with tempfile.TemporaryDirectory(prefix="ayana-threshold-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_threshold.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_THRESHOLD_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Threshold/{rel} isn't what gen_threshold.py writes: run it again")
        project = os.path.join(tmp, "Threshold")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "17"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if not 0 < log.find("The doors are open") < log.find("The cutscene is over after 15.0 seconds"):
            raise SystemExit(f"FAILED: the cutscene didn't get to its end\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
