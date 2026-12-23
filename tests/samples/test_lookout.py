#!/usr/bin/env python3
"""The Lookout sample (TODO 5.18, D-369): its files are what tools/samples/gen_lookout.py writes, and played headless the explorer
walks out from under the porch, and the weather changes, without an error.

    test_lookout.py PLAYER REPO_DIR
"""

import os
import shutil
import subprocess
import sys
import tempfile

from compare import same


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Lookout")
    with tempfile.TemporaryDirectory(prefix="ayana-lookout-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_lookout.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_LOOKOUT_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Lookout/{rel} isn't what gen_lookout.py writes: run it again")
        project = os.path.join(tmp, "Lookout")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "26"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
        if not 0 < log.find("Under the porch") < log.find("In the open") or "Weather: Rain" not in log:
            raise SystemExit(f"FAILED: the explorer didn't walk, or it didn't rain\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
