#!/usr/bin/env python3
"""ayana-player --wait-for-debugger (D-064).

    test_debugger_wait.py PLAYER PROJECT_DIR

1. Without a debugger, --debugger-timeout gives up and the game still runs (OnStart after the wait).
2. Launched under a debugger (lldb on macOS, gdb on Linux, when installed), the player sees it at once and
   doesn't wait. Skipped where no debugger is available (Windows CI, runners without gdb).
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile

ARGS = ["--headless", "--max-seconds", "0.5", "--wait-for-debugger"]


def report_of(path: str) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def main(player: str, project: str) -> int:
    args = [*ARGS, "--project", project]
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "timeout.json")
        r = subprocess.run([player, *args, "--debugger-timeout", "0.3", "--report-file", out],
                           capture_output=True, text=True, timeout=120)
        rep = report_of(out)
        msgs = [e["message"] for e in rep["log"]]
        if not any(m.startswith("Waiting for a debugger: attach to process") for m in msgs):
            failed.append("the wait wasn't announced")
        if not any("No debugger attached after 0.3 s" in m for m in msgs):
            failed.append("the timeout didn't end the wait")
        if rep["frames"] < 29 or rep["errors"] != 0 or r.returncode != 0:
            failed.append(f"the game didn't run after the wait (frames {rep['frames']}, errors {rep['errors']})")

        debugger = None
        if sys.platform == "darwin" and shutil.which("lldb"):
            debugger = ["lldb", "--batch", "-o", "run", "--"]
        elif sys.platform.startswith("linux") and shutil.which("gdb"):
            debugger = ["gdb", "--batch", "-ex", "run", "--args"]
        if debugger:
            out = os.path.join(tmp, "debugger.json")
            # A long timeout: the run only finishes quickly if the debugger is seen at once.
            subprocess.run([*debugger, player, *args, "--debugger-timeout", "60", "--report-file", out],
                           capture_output=True, text=True, timeout=120)
            if not os.path.exists(out):
                print("SKIPPED: the debugger couldn't launch the player here")
            else:
                msgs = [e["message"] for e in report_of(out)["log"]]
                if not any(m.startswith("Debugger attached") for m in msgs):
                    failed.append(f"{debugger[0]} wasn't detected")
                if any(m.startswith("Waiting for a debugger") for m in msgs):
                    failed.append(f"waited although {debugger[0]} was attached")
        else:
            print("SKIPPED: no debugger to launch the player with")
    for f in failed:
        print("FAILED:", f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
