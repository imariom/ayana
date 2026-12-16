#!/usr/bin/env python3
"""The player shows what the 3D game camera sees now, not where it was when the scene loaded (TODO 2.7, D-245).

    test_player_camera.py PLAYER

Plays one scene twice, with the camera left alone and with a script turning it, and compares the pictures. Needs a GPU
and a window server.
"""

import os
import shutil
import subprocess
import sys
import tempfile

SCENE = """ayana-scene 2
name "Main"

entity 00000000000000000000000000000c01 {
  EntityInfo { name "Camera" }
  Transform { position (0 0 6) }
  CameraComponent { mode Perspective }
%s}

entity 00000000000000000000000000000b01 {
  EntityInfo { name "Ball" }
  MeshRenderer { mesh Sphere }
}
"""
SCRIPT = """  Scripts {
    entries [
      { id 0123456789abcdef0123456789abcdef
        language Lua
        path "Scripts/Turn.lua" }
    ]
  }
"""


def picture(player: str, folder: str, name: str, script: str) -> bytes:
    project = os.path.join(folder, name)
    os.makedirs(os.path.join(project, "Assets", "Scenes"))
    os.makedirs(os.path.join(project, "Assets", "Scripts"))
    with open(os.path.join(project, "project.ayana"), "w", encoding="utf-8") as f:
        f.write("name = Camera\nstart_scene = Scenes/Main.scene\n")
    with open(os.path.join(project, "Assets", "Scenes", "Main.scene"), "w", encoding="utf-8") as f:
        f.write(SCENE % script)
    with open(os.path.join(project, "Assets", "Scripts", "Turn.lua"), "w", encoding="utf-8") as f:
        f.write("function on_update(self, dt)\n    if game.frame() > 3 then self.rotation_3d = vec(0, 15, 30) end\nend\n")
    png = os.path.join(folder, name + ".png")
    r = subprocess.run([player, "--project", project, "--frames", "20", "--screenshot", png], capture_output=True, text=True,
                       timeout=100, errors="replace")
    if r.returncode != 0 or not os.path.exists(png) or "ERROR" in r.stdout + r.stderr:
        raise SystemExit(f"{name}: exit {r.returncode}\n{(r.stdout + r.stderr)[-3000:]}")
    with open(png, "rb") as f:
        return f.read()


def main(player: str) -> int:
    folder = tempfile.mkdtemp(prefix="ayana-camera-")
    try:
        still, again = picture(player, folder, "still", ""), picture(player, folder, "again", "")
        turned = picture(player, folder, "turned", SCRIPT)
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if still != again:
        print("FAILED: the same scene gave two different pictures, so nothing can be told from them")
        return 1
    if turned == still:
        print("FAILED: a script turned the camera, and the picture is the same")
        return 1
    print("ok: the picture follows the camera")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
