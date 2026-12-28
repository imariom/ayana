#!/usr/bin/env python3
"""The Curios sample (TODO 6.1, D-374): its files are what tools/samples/gen_curios.py writes, and it plays without an
error. Playing headless draws nothing: that its material graphs compile is checked in tests/editor/test_shader_graph.cpp.

    test_curios.py PLAYER REPO_DIR EDITOR_TESTS
"""

import os
import shutil
import subprocess
import sys
import tempfile

from compare import same


def main(player: str, repo: str, writer: str) -> int:
    sample = os.path.join(repo, "samples", "Curios")
    with tempfile.TemporaryDirectory(prefix="ayana-curios-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_curios.py"), writer], check=True,
                       capture_output=True, env={**os.environ, "AYANA_CURIOS_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Curios/{rel} isn't what gen_curios.py writes: run it again")
        project = os.path.join(tmp, "Curios")
        shutil.copytree(sample, project)
        r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", "3"],
                           capture_output=True, text=True, timeout=180, errors="replace")
        log = r.stdout + r.stderr
        if r.returncode != 0 or " ERROR " in log or " WARN " in log:
            raise SystemExit(f"FAILED: exit {r.returncode}\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
