#!/usr/bin/env python3
"""The Highland sample (TODO 5.16, D-367): its files are what tools/samples/gen_highland.py writes, and played headless the explorer
walks from the gravel onto the grass and back, and into the cave and out again, without falling through the ground or an error.

    test_highland.py PLAYER REPO_DIR
"""

import os
import shutil
import subprocess
import sys
import tempfile

from compare import same


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Highland")
    with tempfile.TemporaryDirectory(prefix="ayana-highland-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_highland.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_HIGHLAND_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Highland/{rel} isn't what gen_highland.py writes: run it again")
        project = os.path.join(tmp, "Highland")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "60"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if not 0 < log.find("On Gravel") < log.find("On Grass") < log.rfind("On Gravel"):
            raise SystemExit(f"FAILED: the explorer didn't walk over gravel, grass and gravel\n{log[-3000:]}")
        if not 0 < log.find("Into the cave") < log.find("Out of the cave"):
            raise SystemExit(f"FAILED: the explorer didn't walk into the cave and out\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
