#!/usr/bin/env python3
"""Speed and memory budgets, measured by the apps themselves (--frame-stats; polish 6.5, D-157).

    test_perf.py PLAYER EDITOR REPO_DIR

Meant for a Release build on the reference machine (an M1): configure with -DAYANA_PERF_TESTS=ON, then
`ctest -L perf`. Each case runs on a copy, writes its numbers, and fails when it misses its budget. The frame times
are measured without vsync. The table it prints is what docs/STABILITY.md quotes.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile

BUDGET_MS = 16.6  # 60 fps


def measure(app: str, project: str, out: str, *extra: str) -> dict:
    stats = os.path.join(out, "stats.json")
    cmd = [app, "--project", project, "--frames", "900", "--frame-stats", stats, *extra]
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=600, errors="replace")
    if result.returncode != 0 or not os.path.exists(stats):
        print((result.stdout + result.stderr)[-3000:])
        raise RuntimeError(f"{os.path.basename(app)} exited with {result.returncode}")
    with open(stats, encoding="utf-8") as f:
        return json.load(f)


def main(player: str, editor: str, repo: str) -> int:
    failed = []
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        emberwood = os.path.join(tmp, "Emberwood")
        shutil.copytree(os.path.join(repo, "samples", "emberwood"), emberwood,
                        ignore=shutil.ignore_patterns(".ayana", "Library", "build", "bin", "obj"))
        maker = os.path.join(repo, "tools", "perf", "make_sprite_scene.py")
        sprites = {}
        for n in (20000, 50000):
            sprites[n] = os.path.join(tmp, f"Sprites{n}")
            subprocess.run([sys.executable, maker, os.path.join(repo, "samples", "Sandbox"), sprites[n], str(n)],
                           check=True, capture_output=True)
        editor_args = ("--size", "1440x900")
        # (name, app, project, extra args, which number has the budget)
        cases = [
            ("Emberwood, player", player, emberwood, (), "p99Ms"),
            ("Emberwood, playing in the editor", editor, emberwood, ("--play", *editor_args), "p99Ms"),
            ("20,000 moving sprites, playing in the editor", editor, sprites[20000], ("--play", *editor_args), "p99Ms"),
            ("50,000 moving sprites, player", player, sprites[50000], (), "meanMs"),
        ]
        for name, app, project, extra, key in cases:
            try:
                s = measure(app, project, tmp, *extra)
            except RuntimeError as e:
                failed.append(f"{name}: {e}")
                continue
            ok = s[key] < BUDGET_MS
            rows.append((name, s, key, ok))
            if not ok:
                failed.append(f"{name}: {key} {s[key]:.1f} ms, over {BUDGET_MS} ms")
    print(f"{'case':46} {'mean':>7} {'p50':>7} {'p99':>7} {'worst':>7} {'peak MB':>8} {'end MB':>7}  budget")
    for name, s, key, ok in rows:
        print(f"{name:46} {s['meanMs']:7.1f} {s['p50Ms']:7.1f} {s['p99Ms']:7.1f} {s['worstMs']:7.1f} "
              f"{s['peakMemoryMB']:8.0f} {s['endMemoryMB']:7.0f}  {key[:-2]} < {BUDGET_MS} {'ok' if ok else 'MISSED'}")
    for f in failed:
        print("FAILED: " + f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3]))
