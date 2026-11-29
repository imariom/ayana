#!/usr/bin/env python3
"""ayana-player --headless with C# scripts (D-057), on the project the csharp_scripts test leaves behind.

    test_playtest_csharp.py PLAYER PROJECT_DIR [--aot]

--aot (D-059): publishes the game code with NativeAOT (--build-scripts), runs it, and requires the same watched
values as the hosted (JIT) run.
"""

import json
import subprocess
import sys


def run(player: str, project: str, extra: list) -> dict:
    cmd = [player, "--headless", "--project", project, "--max-seconds", "1", "--watch", "Wheel.rotation",
           "--watch", "Wheel.tag", "--watch", "Wheel.CSharpScript.className", "--report", "json", *extra]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    if r.returncode != 0:
        print(r.stdout, r.stderr)
        raise SystemExit(1)
    return json.loads(r.stdout)


def main(player: str, project: str, aot: bool) -> int:
    report = run(player, project, ["--csharp", "jit"])
    if aot:
        jit_watch = report["watch"]
        report = run(player, project, ["--csharp", "aot", "--build-scripts"])
        if report["watch"] != jit_watch:
            print("FAILED: NativeAOT and JIT differ:", report["watch"], jit_watch)
            return 1
        if not any("NativeAOT" in e["message"] for e in report["log"]):
            print("FAILED: the run didn't use the native library")
            print(json.dumps(report, indent=1))
            return 1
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
    sys.exit(main(sys.argv[1], sys.argv[2], "--aot" in sys.argv[3:]))
