#!/usr/bin/env python3
"""An installed copy of Ayana runs without the source and build folders (D-203).

    test_installed_copy.py CMAKE BUILD_DIR SOURCE_DIR [--dotnet] [--cpp] [--app] [--dxc]

Installs into a temporary folder with a space in its name, moves it, and from there plays the sample it carries, a C#
project (--dotnet, built there) and a C++ one (--cpp, built there). On macOS the programs can't read the source or
build folder while they do (sandbox-exec), so a path compiled into them fails the test.

--app does the same with Ayana.app (D-234), and also checks its signature and icon, and starts its editor.
--dxc: it has Direct3D's shader compiler too (Windows, D-387).
"""

import json
import os
import plistlib
import shutil
import subprocess
import sys

# On Windows a program that has just ended can stay locked for a moment, and a folder that can't be removed yet mustn't
# fail a test that passed.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gameplay"))
from run_parity import scratch_dir  # noqa: E402


def main(cmake: str, build: str, source: str, dotnet: bool, cpp: bool, app: bool, dxc: bool) -> int:
    build, source = os.path.realpath(build), os.path.realpath(source)
    with scratch_dir("ayana-installed-") as tmp:
        tmp = os.path.realpath(tmp)
        first, home = os.path.join(tmp, "first"), os.path.join(tmp, "Ayana Copy")
        subprocess.run([cmake, "--install", build, "--component", "ayana-app" if app else "ayana", "--prefix", first],
                       check=True, stdout=subprocess.DEVNULL)
        os.rename(first, home)
        exe = ".exe" if os.name == "nt" else ""
        contents = os.path.join(home, "Ayana.app", "Contents")
        programs = os.path.join(contents, "MacOS") if app else os.path.join(home, "bin")
        data = os.path.join(contents, "Resources", "ayana") if app else os.path.join(home, "share", "ayana")
        player = os.path.join(programs, "ayana-player" + exe)
        samples = os.path.join(data, "samples")
        if app:  # before anything runs: the sample below is played in place, and may write next to itself
            signed = subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", os.path.dirname(contents)],
                                    capture_output=True, text=True)
            if signed.returncode != 0:
                print("FAILED: the app's signature:", signed.stderr)
                return 1
            with open(os.path.join(contents, "Info.plist"), "rb") as f:
                info = plistlib.load(f)
            for file in (os.path.join("MacOS", info["CFBundleExecutable"]),
                         os.path.join("Resources", info["CFBundleIconFile"] + ".icns")):
                if not os.path.isfile(os.path.join(contents, file)):
                    print("FAILED: Info.plist names", file, "which isn't there")
                    return 1
            print("the app's signature and icon ok")

        # No compiler or build server may outlive this: started in the sandbox below, it couldn't read the source folder, and
        # would fail the C# builds of whatever test runs next.
        os.environ.update(UseSharedCompilation="false", MSBUILDDISABLENODEREUSE="1")
        prefix = []
        if sys.platform == "darwin" and os.path.exists("/usr/bin/sandbox-exec"):
            # The build folder is normally inside the source folder; deny both in case it isn't.
            rules = "".join(f'(deny file-read-data (subpath "{p}"))' for p in (source, build))
            prefix = ["/usr/bin/sandbox-exec", "-p", "(version 1)(allow default)" + rules]
            denied = subprocess.run([*prefix, "/bin/cat", os.path.join(source, "README.md")], capture_output=True)
            if denied.returncode == 0:
                print("FAILED: the sandbox doesn't hide the source folder")
                return 1

        # What the libraries' licenses ask to go with it (D-373).
        for file in ("LICENSE", "THIRD_PARTY_NOTICES.md", os.path.join("licenses", "dotnet-third-party-notices.txt"),
                     os.path.join("slang", "LICENSE"), os.path.join("slang", "third-party-notices", "glslang-LICENSE.txt")):
            if not os.path.isfile(os.path.join(data, file)):
                print("FAILED:", file, "isn't installed")
                return 1

        # What a project's own shaders are compiled with (D-354).
        for target in ("metal", "spirv"):
            made = os.path.join(tmp, "sprite." + target)
            r = subprocess.run([*prefix, os.path.join(data, "slang", "bin", "slangc" + exe), os.path.join(data, "shaders", "sprite.slang"),
                                "-target", target, "-o", made], capture_output=True, text=True, cwd=tmp, timeout=120)
            if r.returncode != 0 or not os.path.isfile(made):
                print("FAILED: the shader compiler:", r.stdout[-2000:], r.stderr[-2000:])
                return 1
        if dxc:  # Direct3D's compiler comes with it (D-387), not from a Windows SDK
            for file in ("dxcompiler.dll", "dxil.dll"):
                if not os.path.isfile(os.path.join(data, "slang", "bin", file)):
                    print("FAILED:", file, "isn't installed")
                    return 1
            made = os.path.join(tmp, "sprite.dxil")
            r = subprocess.run([os.path.join(data, "slang", "bin", "slangc" + exe), os.path.join(data, "shaders", "sprite.slang"), "-target", "dxil",
                                "-profile", "sm_6_0", "-DSV_VulkanInstanceID=AYANA_INSTANCE", "-DSV_VulkanVertexID=AYANA_VERTEX", "-dxc-path",
                                os.path.join(data, "slang", "bin"), "-entry", "fsMain", "-stage", "fragment", "-o", made],
                               capture_output=True, text=True, cwd=tmp, timeout=120)
            if r.returncode != 0 or not os.path.isfile(made):
                print("FAILED: Direct3D's shader compiler:", r.stdout[-2000:], r.stderr[-2000:])
                return 1
        print("the shader compiler ok")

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

        if app:
            shot = os.path.join(tmp, "hub.png")
            r = subprocess.run([*prefix, os.path.join(programs, "ayana-editor"), "--hub", "--settings-dir",
                                os.path.join(tmp, "settings"), "--frames", "60", "--size", "1280x800", "--screenshot", shot],
                               capture_output=True, text=True, cwd="/", timeout=300)
            if r.returncode != 0 or " ERROR " in r.stdout + r.stderr or not os.path.exists(shot):
                print(r.stdout[-4000:], r.stderr[-4000:])
                raise SystemExit(f"FAILED: the editor: exit {r.returncode}")
            print("the editor ok")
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
    sys.exit(main(*sys.argv[1:4], "--dotnet" in sys.argv[4:], "--cpp" in sys.argv[4:], "--app" in sys.argv[4:], "--dxc" in sys.argv[4:]))
