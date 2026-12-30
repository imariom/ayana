"""What the tests of Milestone 6's samples share: that a sample is what its generator writes, and playing a copy of it headless."""

import json
import os
import shutil
import subprocess
import sys

from compare import same


class Check:
    def __init__(self, player: str, repo: str, name: str, tmp: str):
        self.player, self.name, self.tmp = player, name, tmp
        self.sample = os.path.join(repo, "samples", name)
        self.repo, self.runs = repo, 0

    def fail(self, why: str) -> None:
        raise SystemExit(f"FAILED: {self.name}: {why}")

    def as_written(self, *arguments: str) -> None:
        made, script = os.path.join(self.tmp, "made"), f"gen_{self.name.lower()}.py"
        subprocess.run([sys.executable, os.path.join(self.repo, "tools", "samples", script), *arguments], check=True, capture_output=True,
                       env={**os.environ, f"AYANA_{self.name.upper()}_OUT": made})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(self.sample, rel)):
                    self.fail(f"{rel} isn't what {script} writes: run it again")

    def play(self, seconds: float, *options: str, watch=(), change=None) -> tuple:
        """What's watched at the end, and the log. Fails when an error or a warning is logged. `change` is given the copy's folder first."""
        self.runs += 1
        project = os.path.join(self.tmp, f"{self.name}-{self.runs}")
        shutil.copytree(self.sample, project, ignore=shutil.ignore_patterns("Library"))
        if change:
            change(project)
        r = subprocess.run([self.player, "--project", project, "--headless", "--max-seconds", str(seconds), "--report", "json", *options,
                            *(a for w in watch for a in ("--watch", w))], capture_output=True, text=True, timeout=200, errors="replace")
        if r.returncode != 0 or " ERROR " in r.stderr or " WARN " in r.stderr:
            self.fail(f"exit {r.returncode}\n{(r.stdout + r.stderr)[-3000:]}")
        return json.loads(r.stdout)["watch"], r.stderr
