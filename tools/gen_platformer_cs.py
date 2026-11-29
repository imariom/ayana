#!/usr/bin/env python3
"""Regenerates the "2D Platformer (C#)" template overlay (samples/PlatformerCS, D-063) from the Sandbox.

The C# template is the Sandbox with its Lua scripts replaced by C# ones (written by hand in
samples/PlatformerCS/Assets/Scripts). The scene and the prefabs are the Sandbox's with each LuaScript component
turned into a CSharpScript naming the matching class. Run this after changing the Sandbox's Main.scene or prefabs:

    python3 tools/gen_platformer_cs.py
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SANDBOX = os.path.join(ROOT, "samples", "Sandbox")
OVERLAY = os.path.join(ROOT, "samples", "PlatformerCS")

CLASSES = {
    "Scripts/player.lua": "PlayerController",
    "Scripts/coin.lua": "CoinPickup",
    "Scripts/slime.lua": "Slime",
    "Scripts/goal.lua": "Goal",
    "Scripts/camera.lua": "CameraFollow",
    "Scripts/hud.lua": "Hud",
}
FILES = ["Assets/Scenes/Main.scene", "Assets/Prefabs/Coin.prefab", "Assets/Prefabs/Slime.prefab"]

BLOCK = re.compile(r'^(?P<indent>[ \t]*)LuaScript \{\n'
                   r'(?P=indent)  path @[0-9a-f]+ "(?P<path>[^"]+)"\n'
                   r'(?P=indent)  enabled (?P<enabled>true|false)\n'
                   r'(?P=indent)  properties \[\]\n'
                   r'(?P=indent)\}\n', re.M)


def convert(text: str, source: str) -> str:
    def replace(m: re.Match) -> str:
        path = m.group("path")
        if path not in CLASSES:
            raise SystemExit(f"{source}: no C# class for {path}")
        i = m.group("indent")
        return (f'{i}CSharpScript {{\n{i}  className "{CLASSES[path]}"\n{i}  enabled {m.group("enabled")}\n'
                f'{i}  properties []\n{i}}}\n')
    out, n = BLOCK.subn(replace, text)
    if "LuaScript" in out:
        raise SystemExit(f"{source}: a LuaScript block this script doesn't understand (property overrides?)")
    return out


def main() -> int:
    for rel in FILES:
        with open(os.path.join(SANDBOX, rel), encoding="utf-8") as f:
            text = convert(f.read(), rel)
        out = os.path.join(OVERLAY, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    with open(os.path.join(OVERLAY, "remove.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Paths removed from the Sandbox copy when the 2D Platformer (C#) template is created (with their .meta)\n")
        for path in sorted(CLASSES):
            f.write(f"Assets/{path}\n")
    print(f"Wrote {len(FILES)} files and remove.txt in {os.path.relpath(OVERLAY, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
