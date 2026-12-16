#!/usr/bin/env python3
"""An installed copy of Ayana runs without the source and build folders (D-203).

    test_installed_copy.py CMAKE BUILD_DIR SOURCE_DIR [--dotnet] [--cpp]

Installs into a temporary folder with a space in its name, moves it, and from there plays the sample it carries, a C#
project (--dotnet, built there) and a C++ one (--cpp, built there). On macOS the programs can't read the source or
build folder while they do (sandbox-exec), so a path compiled into them fails the test.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile


def main(cmake: str, build: str, source: str, dotnet: bool, cpp: bool) -> int:
    build, source = os.path.realpath(build), os.path.realpath(source)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = os.path.realpath(tmp)
        first, home = os.path.join(tmp, "first"), os.path.join(tmp, "Ayana Copy")
        subprocess.run([cmake, "--install", build, "--component", "ayana", "--prefix", first],
                       check=True, stdout=subprocess.DEVNULL)
        os.rename(first, home)
        exe = ".exe" if os.name == "nt" else ""
        player = os.path.join(home, "bin", "ayana-player" + exe)
        samples = os.path.join(home, "share", "ayana", "samples")

        prefix = []
        if sys.platform == "darwin" and os.path.exists("/usr/bin/sandbox-exec"):
            # The build folder is normally inside the source folder; deny both in case it isn't.
            rules = "".join(f'(deny file-read-data (subpath "{p}"))' for p in (source, build))
            prefix = ["/usr/bin/sandbox-exec", "-p", "(version 1)(allow default)" + rules]
            denied = subprocess.run([*prefix, "/bin/cat", os.path.join(source, "README.md")], capture_output=True)
            if denied.returncode == 0:
                print("FAILED: the sandbox doesn't hide the source folder")
                return 1

        def play(name: str, *args: str) -> None:
            r = subprocess.run([*prefix, player, "--headless", "--max-seconds", "1", "--report", "json", *args],
                               capture_output=True, text=True, cwd=tmp, timeout=600)
            if r.returncode != 0:
                print(r.stdout[-4000:], r.stderr[-4000:])
                raise SystemExit(f"FAILED: {name}: exit {r.returncode}")
            errors = json.loads(r.stdout)["errors"]
            if errors:
                print(r.stdout[-4000:], r.stderr[-4000:])
                raise SystemExit(f"FAILED: {name}: {errors} errors")
            print(name, "ok")

        play("its own sample")  # no --project: share/ayana/samples/Sandbox
        if dotnet:
            project = os.path.join(tmp, "Emberwood")
            shutil.copytree(os.path.join(samples, "emberwood"), project)
            play("a C# project", "--project", project, "--build-scripts", "--csharp", "jit")
        if cpp:
            project = os.path.join(tmp, "Cpp Game")
            subprocess.run([sys.executable, os.path.join(source, "tools", "samples", "export_sample.py"),
                            os.path.join(source, "samples", "MeadowDash"), "cpp", project], check=True,
                           stdout=subprocess.DEVNULL)
            play("a C++ project", "--project", project, "--build-scripts")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:4], "--dotnet" in sys.argv[4:], "--cpp" in sys.argv[4:]))
