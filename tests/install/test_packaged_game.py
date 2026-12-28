#!/usr/bin/env python3
"""A packaged game runs on its own (D-207).

    test_packaged_game.py AYANA_BUILD SOURCE_DIR BUILD_DIR LANGUAGES [--window]

Packages Meadow Dash in each language (lua,csharp,cpp), deletes the project, moves the game and plays it headless. On
macOS it can't read Ayana's source and build folders, the .NET SDK or Homebrew while it plays (sandbox-exec).
--window also draws a few frames and checks the screenshot isn't blank. Last, the tilemaps gameplay case packaged: its
terrains (the rules in a picture's .meta file) paint the same tiles as when it's played from source; and the files case, whose data files its script reads.
"""

import json
import os
import re
import shutil
import subprocess
import sys

# On Windows a program that has just ended can stay locked for a moment, and a folder that can't be removed yet mustn't
# fail a test that passed.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gameplay"))
from run_parity import scratch_dir  # noqa: E402


def run(args: list, **kw) -> subprocess.CompletedProcess:
    r = subprocess.run(args, capture_output=True, text=True, timeout=900, **kw)
    if r.returncode != 0:
        raise SystemExit(f"FAILED: {args}: exit {r.returncode}\n{r.stdout[-3000:]}\n{r.stderr[-3000:]}")
    return r


def main(builder: str, source: str, build: str, languages: str, window: bool) -> int:
    source, build = os.path.realpath(source), os.path.realpath(build)
    mac, exe = sys.platform == "darwin", ".exe" if os.name == "nt" else ""
    prefix = []
    if mac and os.path.exists("/usr/bin/sandbox-exec"):
        hidden = [source, build, "/opt/homebrew", "/usr/local/share/dotnet", os.path.expanduser("~/.dotnet"),
                  os.path.expanduser("~/.nuget")]
        prefix = ["/usr/bin/sandbox-exec", "-p",
                  "(version 1)(allow default)" + "".join(f'(deny file-read-data (subpath "{p}"))' for p in hidden)]
    for language in languages.split(","):
        with scratch_dir("ayana-packaged-") as tmp:
            tmp = os.path.realpath(tmp)
            project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
            run([sys.executable, os.path.join(source, "tools", "samples", "export_sample.py"),
                 os.path.join(source, "samples", "MeadowDash"), language, project])
            run([builder, project, "--output", out])
            run([builder, project, "--output", out])  # again: the first one is replaced
            made = os.listdir(out)
            if len(made) != 1:
                raise SystemExit(f"FAILED: {language}: {made} in the output folder")
            shutil.rmtree(project)
            home = os.path.join(tmp, "Moved Here")
            os.rename(out, home)
            game = os.path.join(home, made[0])
            name = os.path.splitext(made[0])[0] if mac else made[0]
            program = os.path.join(game, "Contents", "MacOS", name) if mac else os.path.join(game, name + exe)
            if mac:
                run(["/usr/bin/codesign", "--verify", "--deep", "--strict", game])
            # Its small textures were packed together when it was built, not while it runs (D-274).
            with open(os.path.join(game, "Contents", "Resources", "game.pak") if mac else os.path.join(game, "game.pak"), "rb") as f:
                if b"Imported/Atlases/atlases.txt" not in f.read():
                    raise SystemExit(f"FAILED: {language}: no texture pages in the pack")
            # The libraries' notices go with it, and .NET's own with the game that has it inside (D-373).
            resources = os.path.join(game, "Contents", "Resources") if mac else game
            for notices, wanted in (("THIRD_PARTY_NOTICES.md", True), ("dotnet-third-party-notices.txt", language == "csharp")):
                if os.path.isfile(os.path.join(resources, notices)) != wanted:
                    raise SystemExit(f"FAILED: {language}: {notices} {'is missing' if wanted else 'is there'}")
            mine = ["--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")]
            r = run([*prefix, program, "--headless", "--max-seconds", "2", "--report", "json", *mine], cwd=tmp)
            report = json.loads(r.stdout)
            if report["errors"]:
                raise SystemExit(f"FAILED: {language}: {report['errors']} errors\n{r.stderr[-3000:]}")
            if window:
                shot = os.path.join(tmp, "shot.png")
                r = run([*prefix, program, "--frames", "30", "--screenshot", shot, *mine], cwd=tmp)
                if os.path.getsize(shot) < 5000:  # one flat color compresses to much less
                    raise SystemExit(f"FAILED: {language}: the screenshot is blank")
                if "[error]" in (r.stdout + r.stderr).lower():
                    raise SystemExit(f"FAILED: {language}: errors\n{(r.stdout + r.stderr)[-3000:]}")
            print(language, "ok")

    # The textures of 3D materials go in compressed, so that the game doesn't do it at its start (D-266).
    with scratch_dir("ayana-packaged-") as tmp:
        project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
        assets = os.path.join(project, "Assets")
        os.makedirs(os.path.join(assets, "Scenes"))
        with open(os.path.join(project, "project.ayana"), "w") as f:
            f.write("name = Wall\nstart_scene = Scenes/Main.scene\nengine_version = 0.1.0\n")
        with open(os.path.join(assets, "wall.tga"), "wb") as f:  # 128 x 128
            f.write(bytes([0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 128, 0, 128, 0, 32, 0x28]))
            f.write(b"".join(bytes([x, y * 2, x ^ y, 255]) for y in range(128) for x in range(128)))
        with open(os.path.join(assets, "wall.material"), "w") as f:
            f.write("base_color_texture = wall.tga\nnormal_texture = wall.tga\nshader = wave.shader\n")
        with open(os.path.join(assets, "wave.shader"), "w") as f:  # compiled now: a game has no compiler (D-354)
            f.write("//@ mesh\nvoid surface(inout Surface s) { s.emissive += float3(0.0, 0.5, 0.0) * sin(time()); }\n")
        with open(os.path.join(assets, "glow.lua"), "w") as f:  # one of the engine's styles, by name (D-355)
            f.write('function on_start(self) self:set_material("engine:Rim Light") end\n')
        with open(os.path.join(assets, "Scenes", "Main.scene"), "w") as f:
            f.write('ayana-scene 2\nname "Main"\nentity 00000000000000000000000000000b01 {\n  EntityInfo { name "Wall" }\n'
                    '  MeshRenderer { materialAsset "wall.material" }\n}\n')
        run([builder, project, "--output", out])
        made = os.path.join(out, os.listdir(out)[0])
        pack = os.path.join(made, "Contents", "Resources", "game.pak") if mac else os.path.join(made, "game.pak")
        with open(pack, "rb") as f:
            packed = f.read()
        shaders = packed.count(b"Imported/shader-")
        count = packed.count(b"Imported/") - shaders
        if count != 2:  # as a color, and as a normal map
            raise SystemExit(f"FAILED: {count} compressed textures in the pack, not 2")
        # The project's and the one style it names, which is for meshes: for Metal and Vulkan on a Mac, Vulkan and Direct3D 12 on Windows, Vulkan on Linux.
        if shaders != 2 * (1 if sys.platform.startswith("linux") else 2):
            raise SystemExit(f"FAILED: {shaders} compiled shaders in the pack")
        print("textures and shaders ok")

    # A virtual model's clusters go in, so that the game reads them level by level (D-362).
    with scratch_dir("ayana-packaged-") as tmp:
        project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
        shutil.copytree(os.path.join(source, "samples", "Boulders"), project)
        run([builder, project, "--output", out])
        shutil.rmtree(project)
        made = os.listdir(out)[0]
        game = os.path.join(out, made)
        with open(os.path.join(game, "Contents", "Resources", "game.pak") if mac else os.path.join(game, "game.pak"), "rb") as f:
            clusters = len(set(re.findall(rb"Imported/[0-9a-f]{2}/[0-9a-f]{32}-0\.bin", f.read())))
        if clusters != 2:  # the whole model's, and its one part's
            raise SystemExit(f"FAILED: {clusters} files of clusters in the pack, not 2")
        name = os.path.splitext(made)[0] if mac else made
        program = os.path.join(game, "Contents", "MacOS", name) if mac else os.path.join(game, name + exe)
        shot = ["--frames", "60", "--screenshot", os.path.join(tmp, "shot.png")] if window else ["--headless", "--max-seconds", "2"]
        r = run([program, *shot, "--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")], cwd=tmp)
        if any(w in r.stdout + r.stderr for w in (" ERROR ", " WARN ")):
            raise SystemExit(f"FAILED: virtual models:\n{(r.stdout + r.stderr)[-3000:]}")
        print("virtual models ok")

    # Cases that read what packages once left out: terrains (.meta files) and data files (D-375).
    for case, sign in (("tilemaps", "terrain 'Grass'"), ("files", "name,price")):
        with scratch_dir("ayana-packaged-") as tmp:
            project, out = os.path.join(tmp, "project"), os.path.join(tmp, "out")
            run([sys.executable, os.path.join(source, "tools", "samples", "export_sample.py"),
                 os.path.join(source, "tests", "gameplay", case), "lua", project])
            play = ["--headless", "--max-seconds", "3", "--save-dir", os.path.join(tmp, "save"), "--crash-dir", os.path.join(tmp, "crashes")]
            player = os.path.join(os.path.dirname(builder), "ayana-player" + exe)

            def lines(r: subprocess.CompletedProcess) -> list:
                return [s[s.index("parity: "):] for s in (r.stdout + r.stderr).splitlines() if "parity: " in s]
            wanted = lines(run([player, "--project", project, *play]))
            run([builder, project, "--output", out])
            shutil.rmtree(project)
            made = os.listdir(out)[0]
            game = os.path.join(out, made)
            name = os.path.splitext(made)[0] if mac else made
            got = lines(run([os.path.join(game, "Contents", "MacOS", name) if mac else os.path.join(game, name + exe), *play], cwd=tmp))
            if got != wanted or not any(sign in s for s in got):
                raise SystemExit(f"FAILED: {case}: packaged {got}, from source {wanted}")
            print(case, "ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:5], "--window" in sys.argv[5:]))
