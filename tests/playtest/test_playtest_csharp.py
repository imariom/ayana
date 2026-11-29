#!/usr/bin/env python3
"""ayana-player --headless with C# scripts (D-057), on the project the csharp_scripts test leaves behind.

    test_playtest_csharp.py PLAYER PROJECT_DIR
"""

import json
import subprocess
import sys


def main(player: str, project: str) -> int:
    cmd = [player, "--headless", "--project", project, "--max-seconds", "1", "--watch", "Wheel.rotation",
           "--watch", "Wheel.tag", "--watch", "Wheel.CSharpScript.className", "--report", "json"]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        print(r.stdout, r.stderr)
        return 1
    report = json.loads(r.stdout)
    w = report["watch"]
    messages = [e["message"] for e in report["log"]]
    checks = {
        "Spinner ran with the scene's overrides": any("Spinner start: Wheel speed 180 label fast" in m for m in messages),
        "180 degrees/s for 1 s": abs(w["Wheel.rotation"] - 180.0) < 0.1,
        "OnUpdate ran (tag set on the third update)": w["Wheel.tag"] == "spun",
        "the component is reflected": w["Wheel.CSharpScript.className"] == "Spinner",
        "no errors": report["errors"] == 0,
    }
    failed = [name for name, ok in checks.items() if not ok]
    for name in failed:
        print("FAILED:", name)
    if failed:
        print(json.dumps(report, indent=1))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
