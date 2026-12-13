#!/usr/bin/env python3
"""A copy of the Sandbox with many moving sprites in view (polish 6.5).

    make_sprite_scene.py SANDBOX_DIR OUT_DIR COUNT [--still]

Adds COUNT coins to Scenes/Main.scene, spread over what the game camera sees. Each one plays the coin's 4-frame
animation and spins with a Rotator, so every sprite's transform and frame change every frame: the engine's cost
per moving sprite, without scripts. At 0.4 scale a coin is about 26 pixels across, a classic bunnymark sprite: at
full size 50,000 of them measure the GPU's fill rate instead. --still leaves out the animation and the spin (the earlier 20,000-sprite case).
The positions come from a fixed seed, so runs compare.
"""

import os
import random
import shutil
import sys

COIN = '@53aef8f68df44ae7a5c1e5176fa157d4 "Textures/coin.png"'


def sprite(i: int, rng: random.Random, still: bool) -> str:
    x = rng.uniform(-1.5, 17.5)
    y = rng.uniform(-2.0, 9.0)
    spin = "" if still else f"""
  Rotator {{
    enabled true
    axis (0 0 1)
    degreesPerSecond {rng.uniform(-180.0, 180.0):.1f}
  }}"""
    return f"""
entity {0xB0000000000000000000000000000000 + i:032x} {{
  EntityInfo {{
    name "Sprite {i}"
    tag ""
    active true
    layer 0
  }}
  Transform {{
    position ({x:.3f} {y:.3f} 0)
    rotation (0 0 0 1)
    scale (0.4 0.4 1)
  }}
  SpriteRenderer {{
    enabled true
    texture {COIN}
    columns 4
    rows 1
    firstFrame 0
    frameCount {1 if still else 4}
    fps {0 if still else 8}
    color (1 1 1 1)
    order 50
    flipX false
    blend Alpha
    emissive 0
    brightness 1
    pixelsPerUnit 16
  }}{spin}
}}
"""


def main(src: str, out: str, count: int, still: bool) -> int:
    if os.path.exists(out):
        shutil.rmtree(out)
    shutil.copytree(src, out, ignore=shutil.ignore_patterns(".ayana", "Library", "build", "bin", "obj"))
    rng = random.Random(6_5)
    with open(os.path.join(out, "Assets", "Scenes", "Main.scene"), "a", encoding="utf-8") as f:
        for i in range(count):
            f.write(sprite(i, rng, still))
    print(f"{out}: Main.scene with {count} {'still' if still else 'moving'} sprites")
    return 0


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--still"]
    if len(args) != 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(args[0], args[1], int(args[2]), "--still" in sys.argv))
