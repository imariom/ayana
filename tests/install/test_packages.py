#!/usr/bin/env python3
"""A game with a package in it (TODO 7.2, D-404): scripts of the package, its prefab and its data file work in the project, and again in the game
that ayana-build makes of it. Then ayana-build adds, restores and removes it.

    test_packages.py AYANA_BUILD AYANA_PLAYER [csharp]
"""

import os
import sys

from test_build_automation import check, run, scratch_dir

GUID = "7d0a618f8dfe26b122ac33530afe53{:02x}"


def script(number: int, language: str, path: str, name: str = "") -> str:
    return f'{{ id {GUID.format(number)} language {language} path "{path}" className "{name}" enabled true properties [ ] }}'


def main(builder: str, player: str, *languages: str) -> int:
    with scratch_dir("ayana-packages-") as tmp:
        project = os.path.join(os.path.realpath(tmp), "Game")

        def write(path: str, text: str):
            os.makedirs(os.path.dirname(os.path.join(project, path)), exist_ok=True)
            with open(os.path.join(project, path), "w", encoding="utf-8") as f:
                f.write(text)
        csharp = "csharp" in languages
        write("project.ayana", "name = Packed\nstart_scene = Scenes/Main.scene\nengine_version = 0.1.0\n")
        write("Assets/Scenes/Main.scene", 'ayana-scene 2\nname "Main"\nentity 00000000000000000000000000000b01 {\n  EntityInfo { name "One" }\n  Scripts { entries [ '
              + script(1, "Lua", "Packages/studio.talk/Scripts/talk.lua") + (" " + script(2, "CSharp", "", "Talker") if csharp else "") + " ] }\n}\n")
        inside = "Packages/studio.talk/"
        write(inside + "package.ayana", "id = studio.talk\nname = Talk\nversion = 1.0\n")
        write(inside + "Assets/Scripts/talk.lua", 'function on_start(self)\n    print(assets.read_text("Packages/studio.talk/Data/words.txt"))\n'
              '    print("made " .. scene.instantiate("Packages/studio.talk/Prefabs/Box.prefab", vec(1, 2, 3)).name)\nend\n')
        write(inside + "Assets/Data/words.txt", "words of a package")
        write(inside + "Assets/Prefabs/Box.prefab", 'ayana-scene 2\nname "Box"\nentity 00000000000000000000000000000c01 {\n  EntityInfo { name "Box" }\n}\n')
        if csharp:
            write(inside + "Assets/Scripts/Talker.cs", 'using Ayana;\npublic class Talker : Behaviour\n{\n    public override void OnStart() => Engine.Print("C# of a package");\n}\n')
        wanted = ["words of a package", "made Box"] + (["C# of a package"] if csharp else [])

        def said(log: str, where: str):
            for line in wanted:
                check(line in log, f"{where}: no '{line}' in\n{log[-3000:]}")
            check(" ERROR " not in log and " WARN " not in log, f"{where}:\n{log[-3000:]}")
        said(run(player, "--project", project, "--headless", "--frames", "5", *(["--build-scripts"] if csharp else [])), "in the project")
        out = os.path.join(os.path.realpath(tmp), "out")
        run(builder, project, "--output", out)
        game = {"darwin": "Packed.app/Contents/MacOS/Packed", "win32": "Packed/Packed.exe"}.get(sys.platform, "Packed/Packed")
        said(run(os.path.join(out, game), "--headless", "--frames", "5"), "the packaged game")

        # The same package from elsewhere (D-405): added, missing, back again, removed.
        away, here = os.path.join(os.path.realpath(tmp), "talk"), os.path.join(project, "Packages", "studio.talk")
        os.rename(here, away)
        check("Talk 1.0 is in Packages/studio.talk" in run(builder, project, "--add-package", away), "not added")
        check("studio.talk 1.0  ../talk" in run(builder, project, "--packages"), "not listed")
        os.rename(here, away + "-installed")
        check("--restore-packages" in run(builder, project, "--output", out, code=1), "built without a package it needs")
        run(builder, project, "--restore-packages")
        run(builder, project, "--output", out)
        said(run(os.path.join(out, game), "--headless", "--frames", "5"), "the packaged game, with the package restored")
        run(builder, project, "--remove-package", "studio.talk")
        check(not os.path.exists(here) and os.path.exists(os.path.join(away, "package.ayana")), "removed the wrong one")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
