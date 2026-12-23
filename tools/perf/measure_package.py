#!/usr/bin/env python3
"""A packaged game's download size and startup time, against their limits (TODO 4.9, D-276).

    measure_package.py BUILD_DIR REPO_DIR [--limits FILE] [--runs N] [--json FILE]

Packages Meadow Dash (Lua, 2D) and The Lost Gate (C#, 3D; only with the .NET SDK) with BUILD_DIR's ayana-build, then:

* size: the game's folder on disk, and zipped as it would be downloaded;
* startup: from the system creating the process to the end of its first frame (--frame-stats' startupMs). The first
  launch after packaging is "cold" (the system checks the new program; shaders compile); "warm" is the middle of the
  next N, measured a second time when it's over its limit.

Prints a table, and adds it to the GitHub job summary when there is one. Fails when a number is over its limit in
--limits (default: tools/perf/package_limits.json) for this platform. Meant for a Release build: CI's macOS job runs it.
"""

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import zipfile

MB = 1024 * 1024


def run(args: list, **kw) -> subprocess.CompletedProcess:
    r = subprocess.run(args, capture_output=True, text=True, timeout=900, errors="replace", **kw)
    if r.returncode != 0:
        raise SystemExit(f"FAILED: {args}: exit {r.returncode}\n{r.stdout[-3000:]}\n{r.stderr[-3000:]}")
    return r


def folder_bytes(path: str) -> int:
    total = 0
    for root, _, files in os.walk(path):
        for name in files:
            full = os.path.join(root, name)
            if not os.path.islink(full):
                total += os.path.getsize(full)
    return total


def zipped_bytes(path: str, into: str) -> int:
    with zipfile.ZipFile(into, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        base = os.path.dirname(path)
        for root, _, files in os.walk(path):
            for name in files:
                full = os.path.join(root, name)
                z.write(full, os.path.relpath(full, base))
    return os.path.getsize(into)


def program_of(game: str) -> str:
    if sys.platform == "darwin":
        name = os.path.splitext(os.path.basename(game))[0]
        return os.path.join(game, "Contents", "MacOS", name)
    exe = ".exe" if os.name == "nt" else ""
    return os.path.join(game, os.path.basename(game) + exe)


def startup_ms(program: str, tmp: str) -> float:
    stats = os.path.join(tmp, "stats.json")
    if os.path.exists(stats):
        os.remove(stats)
    run([program, "--frames", "3", "--frame-stats", stats, "--save-dir", os.path.join(tmp, "save"),
         "--crash-dir", os.path.join(tmp, "crashes")], cwd=tmp)
    with open(stats, encoding="utf-8") as f:
        value = json.load(f)["startupMs"]
    if value < 0:
        raise SystemExit(f"FAILED: {program}: startup wasn't measured")
    return value


def platform_key() -> str:
    return {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("build")
    parser.add_argument("repo")
    parser.add_argument("--limits", default=None)
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--json", default=None)
    a = parser.parse_args()
    repo = os.path.realpath(a.repo)
    exe = ".exe" if os.name == "nt" else ""
    builder = os.path.join(os.path.realpath(a.build), "bin", "ayana-build" + exe)
    limits_path = a.limits or os.path.join(repo, "tools", "perf", "package_limits.json")
    with open(limits_path, encoding="utf-8") as f:
        limits = json.load(f).get(platform_key(), {})

    rows, failed = [], []
    with tempfile.TemporaryDirectory(prefix="ayana-package-size-") as tmp:
        tmp = os.path.realpath(tmp)
        games = []
        meadow = os.path.join(tmp, "MeadowDash")
        run([sys.executable, os.path.join(repo, "tools", "samples", "export_sample.py"),
             os.path.join(repo, "samples", "MeadowDash"), "lua", meadow])
        games.append(("Meadow Dash (Lua, 2D)", meadow))
        if shutil.which("dotnet"):
            gate = os.path.join(tmp, "LostGate")
            shutil.copytree(os.path.join(repo, "samples", "LostGate"), gate,
                            ignore=shutil.ignore_patterns(".ayana", "Library", "build", "bin", "obj"))
            games.append(("The Lost Gate (C#, 3D)", gate))
        else:
            print("The Lost Gate is left out: no .NET SDK")

        for name, project in games:
            out = os.path.join(tmp, "out-" + os.path.basename(project))
            run([builder, project, "--output", out])
            made = os.listdir(out)
            if len(made) != 1:
                raise SystemExit(f"FAILED: {name}: {made} in the output folder")
            game = os.path.join(out, made[0])
            disk = folder_bytes(game) / MB
            download = zipped_bytes(game, os.path.join(tmp, "game.zip")) / MB
            program = program_of(game)
            cold = startup_ms(program, tmp)
            warm = statistics.median(startup_ms(program, tmp) for _ in range(a.runs))
            most = limits.get(name, {}).get("warmStartupMs")
            if most is not None and warm > most:  # a busy machine, or really slower? The first launch can't be repeated
                time.sleep(20)
                warm = min(warm, statistics.median(startup_ms(program, tmp) for _ in range(a.runs)))
            row = {"game": name, "downloadMB": round(download, 1), "diskMB": round(disk, 1),
                   "coldStartupMs": round(cold), "warmStartupMs": round(warm)}
            mine = limits.get(name, {})
            for key, limit in mine.items():
                if row[key] > limit:
                    failed.append(f"{name}: {key} {row[key]} is over its limit, {limit}")
            row["limits"] = mine
            rows.append(row)

    def cell(row: dict, key: str, unit: str) -> str:
        limit = row["limits"].get(key)
        return f"{row[key]} {unit}" + (f" (limit {limit})" if limit is not None else "")

    lines = [f"### Packaged games on {platform_key()} (TODO 4.9)", "",
             "| Game | Download (zipped) | On disk | Startup, first launch | Startup, later launches |",
             "|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['game']} | {cell(r, 'downloadMB', 'MB')} | {cell(r, 'diskMB', 'MB')} | "
                     f"{cell(r, 'coldStartupMs', 'ms')} | {cell(r, 'warmStartupMs', 'ms')} |")
    table = "\n".join(lines) + "\n"
    print(table)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(table + "\n")
    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(rows, f, indent=2)
    for line in failed:
        print("OVER THE LIMIT:", line)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
