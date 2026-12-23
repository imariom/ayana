#!/usr/bin/env python3
"""The Lamplight sample (TODO 5.6, D-357): its files are what tools/samples/gen_lamplight.py writes, and played headless with keys:

1. The whole game, twice with the same result: Gloam crosses the pit on a crate's shadow and climbs another to the cliff, and both reach the gate.
2. Without the light, Gloam falls where the shadow was; Ember falls with it too.
3. When the oil is gone the game is lost, and Enter starts it again.

    test_lamplight.py PLAYER REPO_DIR
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

# Key, from, to (seconds).
ACROSS = [("d", 0.1, 0.8), ("tab", 1.0, 1.1), ("d", 1.2, 5.2), ("space", 2.55, 2.65)]  # Ember to the crate; Gloam onto it and over the pit
GAME = ACROSS + [("e", 5.5, 5.6),                                                                 # the bridge
                 ("tab", 5.8, 5.9), ("d", 7.5, 10.4), ("space", 7.75, 7.85), ("e", 11.0, 11.1),   # Ember over it; the lantern set down
                 ("tab", 11.3, 11.4), ("d", 11.6, 14.6), ("space", 11.72, 11.82), ("e", 14.9, 15.0),  # Gloam up the shadow; the lift
                 ("tab", 15.2, 15.3), ("e", 15.5, 15.6), ("d", 15.8, 17.75), ("space", 15.95, 16.05),  # Ember takes the lantern to it
                 ("d", 24.8, 26.95), ("tab", 27.2, 27.3), ("d", 27.4, 28.7)]                      # and both to the gate


def same(a: str, b: str) -> bool:
    """Whether two files say the same, whatever their line endings (a Windows checkout may have CRLF)."""
    if not os.path.exists(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        return fa.read().replace(b"\r\n", b"\n") == fb.read().replace(b"\r\n", b"\n")


def main(player: str, repo: str) -> int:
    sample = os.path.join(repo, "samples", "Lamplight")
    with tempfile.TemporaryDirectory(prefix="ayana-lamplight-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_lamplight.py")], check=True,
                       capture_output=True, env={**os.environ, "AYANA_LAMPLIGHT_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Lamplight/{rel} isn't what gen_lamplight.py writes: run it again")

        def play(name: str, seconds: float, keys: list) -> dict:
            project = os.path.join(tmp, name)
            shutil.copytree(sample, project, ignore=shutil.ignore_patterns("Library"))
            holds = [a for key, t0, t1 in keys for a in ("--hold", f"{key}@{t0}-{t1}")]
            r = subprocess.run([player, "--project", project, "--headless", "--max-seconds", str(seconds), "--report", "json", *holds,
                                "--watch", "Ember.position", "--watch", "Gloam.position", "--watch", "=game.state"],
                               capture_output=True, text=True, timeout=240, errors="replace")
            if r.returncode != 0:
                raise SystemExit(f"FAILED: {name}: exit {r.returncode}\n{(r.stdout + r.stderr)[-3000:]}")
            return json.loads(r.stdout)["watch"]

        with ThreadPoolExecutor(3) as pool:
            jobs = {"won": pool.submit(play, "won", 30, GAME), "again": pool.submit(play, "again", 30, GAME),
                    "over": pool.submit(play, "over", 4.2, ACROSS),
                    "dark": pool.submit(play, "dark", 4.2, [("q", 0.85, 0.95)] + ACROSS),
                    "ember": pool.submit(play, "ember", 4.6, [("d", 0.1, 4.0), ("space", 0.95, 1.05)]),
                    "lost": pool.submit(play, "lost", 91, []), "restart": pool.submit(play, "restart", 93, [("enter", 91, 91.1)])}
            got = {name: job.result() for name, job in jobs.items()}
    state = {name: watch["=game.state"] for name, watch in got.items()}
    checks = [
        (state["won"].get("ended") == "won", "the keys play the game to its end"),
        (got["won"] == got["again"], "twice the same"),
        (-1.5 < got["over"]["Gloam.position"][0] < 3 and got["over"]["Gloam.position"][1] > 1, "Gloam walks over the pit on the shadow"),
        (got["dark"]["Gloam.position"][1] < 0, "and falls when the lantern is shut"),
        (got["ember"]["Ember.position"][1] < 0, "Ember falls through the shadow"),
        (state["lost"].get("ended") == "lost", "without oil the game is lost"),
        (state["restart"].get("ended") is None and state["restart"]["oil"] > 0.9, "Enter starts again with a full lantern"),
    ]
    failed = [what for ok, what in checks if not ok]
    if failed:
        raise SystemExit("FAILED: " + "; ".join(failed) + "\n" + json.dumps(got, indent=1))
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
