#!/usr/bin/env python3
"""The Gallery of Mirrors sample (TODO 6.10, D-385): its files are what tools/samples/gen_galleryofmirrors.py writes, and played headless with keys the
explorer walks up to the ball and no further, the visitor goes round, the keys 1 to 3 change how reflections are made, and F how finely. What they look like is tested in tests/gpu/test_rays_gpu.cpp.

    test_galleryofmirrors.py PLAYER REPO_DIR
"""

import sys
import tempfile

from check import Check


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-gallery-") as tmp:
        c = Check(player, repo, "GalleryOfMirrors", tmp)
        c.as_written()
        look = "scene.find('Main Camera').PostProcessing3D."
        reflections = ["=" + look + "tracedReflections", "=" + look + "screenReflections"]
        for key, want in (("1", (1, 0)), ("2", (0, 1)), ("3", (0, 0))):
            watch, _ = c.play(1, "--hold", "2@0.1-0.2", "--hold", f"{key}@0.5-0.6", watch=reflections)
            if tuple(watch[r] for r in reflections) != want:
                c.fail(f"key {key} doesn't set the reflections: {watch}")
        size = "=" + look + "renderScale"
        if c.play(1, "--hold", "f@0.5-0.6", watch=[size])[0][size] != 1:
            c.fail("F doesn't draw it at full size")
        watch, _ = c.play(13, "--hold", "w@0.5-12", "--hold", "shift@0.5-12", watch=["Explorer.position", "Visitor.position"])
        x, _, z = watch["Explorer.position"]
        if abs(x) > 0.7 or not -8.3 < z < -7:
            c.fail(f"the explorer should stand before the ball: {watch}")
        x, _, z = watch["Visitor.position"]
        if abs(x - 3.6) > 0.1 or not -8.1 < z < -2.9:
            c.fail(f"the visitor should be on the way along the works: {watch}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
