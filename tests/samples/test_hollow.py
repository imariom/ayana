#!/usr/bin/env python3
"""The Hollow sample (TODO 5.15, D-366): its files are what tools/samples/gen_hollow.py writes, and played headless the explorer
gets through the hut's door to the music box and then to the spring, without an error.

    test_hollow.py PLAYER REPO_DIR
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
    sample = os.path.join(repo, "samples", "Hollow")
    with tempfile.TemporaryDirectory(prefix="ayana-hollow-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_hollow.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_HOLLOW_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Hollow/{rel} isn't what gen_hollow.py writes: run it again")
        project = os.path.join(tmp, "Hollow")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "24"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if not 0 < log.find("At the music box") < log.find("At the spring"):
            raise SystemExit(f"FAILED: the explorer didn't get around\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
