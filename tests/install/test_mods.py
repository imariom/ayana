#!/usr/bin/env python3
"""A game that allows mods (TODO 7.2 e, D-408): a mod's script runs, stays through a scene change, makes an object of its own prefab and
replaces a file of the game, in the project and in the packaged game. Not in a game that doesn't allow them.

    test_mods.py AYANA_BUILD AYANA_PLAYER
"""

import os
import sys

from test_build_automation import check, run, scratch_dir

SCENE = """ayana-scene 2
name "{0}"
entity 00000000000000000000000000000b0{1} {{
  EntityInfo {{ name "{0}" }}
  Scripts {{ entries [ {{ id 7d0a618f8dfe26b122ac33530afe530{1} language Lua path "Scripts/{2}.lua" className "" enabled true properties [ ] }} ] }}
}}
"""


def main(builder: str, player: str) -> int:
    with scratch_dir("ayana-mods-") as tmp:
        root = os.path.realpath(tmp)
        project, mods = os.path.join(root, "Game"), os.path.join(root, "mods")

        def write(base: str, path: str, text: str):
            os.makedirs(os.path.dirname(os.path.join(base, path)), exist_ok=True)
            with open(os.path.join(base, path), "w", encoding="utf-8") as f:
                f.write(text)

        def settings(more: str):
            write(project, "project.ayana", "name = Modded\nstart_scene = Scenes/One.scene\nengine_version = 0.1.0\n" + more)
        write(project, "Assets/Scenes/One.scene", SCENE.format("One", 1, "one"))
        write(project, "Assets/Scenes/Two.scene", SCENE.format("Two", 2, "two"))
        write(project, "Assets/Data/words.txt", "the game's words")
        write(project, "Assets/Scripts/one.lua", 'function on_start(self)\n    print(assets.read_text("Data/words.txt"))\n'
              '    for i = 1, mods.count() do local id = mods.id(i); print(id .. " " .. mods.version(id) .. " " .. tostring(mods.used(id))) end\n'
              '    print("mods: " .. mods.count())\n    scene.load("Scenes/Two.scene")\nend\n')
        write(project, "Assets/Scripts/two.lua", 'function on_start(self)\n    print("second scene")\n    if mods.count() > 0 then mods.set_enabled("ann.hats", false) end\nend\n')
        write(mods, "ann.hats/package.ayana", "id = ann.hats\nname = Hats\nversion = 1.2\n")
        write(mods, "ann.hats/Assets/Scripts/main.lua", 'local told = false\nfunction on_start(self)\n'
              '    print("made " .. scene.instantiate("Mods/ann.hats/Hat.prefab", vec(1, 2, 3)).name)\n'
              '    print("files: " .. tostring(io) .. " " .. tostring(assets.exists("../secret.txt")))\nend\n'
              'function on_update(self, dt)\n    if not told and scene.current() == "Scenes/Two.scene" then told = true; print("still here") end\nend\n')
        write(mods, "ann.hats/Assets/Hat.prefab", 'ayana-scene 2\nname "Hat"\nentity 00000000000000000000000000000c01 {\n  EntityInfo { name "Hat" }\n}\n')
        write(mods, "ann.hats/Replace/Data/words.txt", "a mod's words")
        wanted = ["a mod's words", "ann.hats 1.2 true", "made Hat", "files: nil false", "second scene", "still here"]
        off = os.path.join(mods, "off.txt")

        def play(where: str, *command: str):
            log = run(*command, "--headless", "--frames", "20", "--mods", mods)
            for line in wanted:
                check(line in log, f"{where}: no '{line}' in\n{log[-3000:]}")
            check(" ERROR " not in log and " WARN " not in log, f"{where}:\n{log[-3000:]}")
            # The game switched it off, for the next start.
            with open(off, encoding="utf-8") as f:
                check(f.read().split() == ["ann.hats"], f"{where}: off.txt")
            log = run(*command, "--headless", "--frames", "20", "--mods", mods)
            check("the game's words" in log and "ann.hats 1.2 false" in log and "made Hat" not in log, f"{where}, switched off:\n{log[-3000:]}")
            os.remove(off)

        out = os.path.join(root, "out")
        game = os.path.join(out, {"darwin": "Modded.app/Contents/MacOS/Modded", "win32": "Modded/Modded.exe"}.get(sys.platform, "Modded/Modded"))
        settings("mods = on\n")
        play("in the project", player, "--project", project)
        run(builder, project, "--output", out)
        play("the packaged game", game)
        # Beside its save data, without --mods.
        save = os.path.join(root, "save")
        os.makedirs(save)
        os.rename(mods, os.path.join(save, "Mods"))
        check("made Hat" in run(game, "--headless", "--frames", "20", "--save-dir", save), "not found beside the save data")
        os.rename(os.path.join(save, "Mods"), mods)
        settings("")
        log = run(player, "--project", project, "--headless", "--frames", "20", "--mods", mods, "--save-dir", save)
        check("the game's words" in log and "mods: 0" in log and "doesn't allow mods" in log, f"not allowed:\n{log[-3000:]}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
