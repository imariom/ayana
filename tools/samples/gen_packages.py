#!/usr/bin/env python3
"""Writes the screens of the gameplay packages (TODO 7.4): packages/ayana.items' Bag.prefab and packages/ayana.dialogue's Talk.prefab, and the .meta
files of what the packages hold. Their scripts and package.ayana are written by hand.

    gen_packages.py
"""

import os

from kit import ROOT, Sample, rect, vec, words

INK, LIGHT, GOLD = (0.05, 0.06, 0.1, 0.92), (0.16, 0.19, 0.28, 1), (1, 0.8, 0.42, 1)
WHOLE = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"
COLUMNS, ROWS = 5, 4


def image(color, more="") -> str:
    return f"  UiImage {{ color {vec(*color)}{more} }}"


def button(target, method, more="") -> str:
    return f'  UiButton {{ hoverColor (1.35 1.35 1.35 1) focusedColor (1.35 1.35 1.35 1) onClick {{ target {target} method "{method}" }}{more} }}'


class Package(Sample):
    def __init__(self, name: str):
        super().__init__(name)
        self.out = os.environ.get("AYANA_PACKAGES_OUT") or os.path.join(ROOT, "packages")
        self.out = os.path.join(self.out, name)

    def prefab(self, name: str, *things: str) -> None:
        self.file(f"Prefabs/{name}.prefab", f'# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_packages.py: change it there.\nayana-scene 2\nname "{name}"\n\n' + "\n\n".join(things) + "\n")

    def script(self, name: str) -> str:
        return super().script(name).replace(f'path "Scripts/{name}.lua"', f'path "Packages/{self.name}/Scripts/{name}.lua"')

    def metas(self) -> None:
        """For the files written by hand."""
        folder = os.path.join(ROOT, "packages", self.name, "Assets", "Scripts")
        for file in sorted(f for f in os.listdir(folder) if f.endswith(".lua")):
            self.write(f"Assets/Scripts/{file}.meta", f"ayana-meta 1\nguid {self.guid('asset', f'Scripts/{file}')}\n")


def bag():
    s = Package("ayana.items")
    me = s.guid("Bag")

    def things():
        top = (0.5, 0)
        yield s.entity("Bag", "  UiCanvas { resolution (1280 720) order 20 }", s.script("bag"))
        yield s.entity("Panel", rect((0, 0), (420, 500)), image(INK), parent="Bag", active=False)
        yield s.entity("Slots", rect((0, 24), (COLUMNS * 76 - 8, ROWS * 76 - 8), top, top), f"  UiLayout {{ mode Grid spacing 8 columns {COLUMNS} cellSize (68 68) }}", parent="Panel")
        for i in range(1, COLUMNS * ROWS + 1):
            yield s.entity(f"Slot {i}", rect((0, 0), (68, 68)), image(LIGHT), button(me, "choose"), parent="Slots")
            yield s.entity(f"Slot {i} Icon", rect((0, 0), (44, 44)), image((1, 1, 1, 1)), parent=f"Slot {i}", active=False)
            yield s.entity(f"Slot {i} Count", rect((-6, -3), (56, 22), (1, 1), (1, 1)), words("", 15, "Right"), parent=f"Slot {i}")
        yield s.entity("Name", rect((0, 342), (380, 30), top, top), words("", 21, "Center", GOLD), parent="Panel")
        yield s.entity("About", rect((0, 374), (380, 48), top, top), words("", 15), parent="Panel")
        yield s.entity("Use", rect((0, -20), (200, 44), (0.5, 1), (0.5, 1)), image(LIGHT), button(me, "use_it"), parent="Panel", active=False)
        yield s.entity("Use Label", WHOLE, words("Use", 18), parent="Use")
    s.prefab("Bag", *things())
    s.metas()


def talk():
    s = Package("ayana.dialogue")
    me = s.guid("Talk")

    def things():
        yield s.entity("Talk", "  UiCanvas { resolution (1280 720) order 10 }", s.script("talk"))
        yield s.entity("Box", rect((0, -36), (820, 150), (0.5, 1), (0.5, 1)), image(INK), button(me, "go_on").replace("1.35 1.35 1.35", "1 1 1"), parent="Talk", active=False)
        yield s.entity("Who", rect((28, 14), (500, 28), (0, 0), (0, 0)), words("", 20, "Left", GOLD), parent="Box")
        yield s.entity("Words", rect((28, 46), (764, 86), (0, 0), (0, 0)), words("", 20, "Left").replace("verticalAlign Middle", "verticalAlign Top"), parent="Box")
        yield s.entity("More", rect((-22, -14), (12, 12), (1, 1), (1, 1)), image(GOLD), parent="Box", active=False)
        yield s.entity("Choices", rect((0, -10), (820, 0), (0.5, 0), (0.5, 1)), "  UiLayout { mode Column spacing 8 align Stretch fitContent true }", parent="Box")
        for i in range(1, 7):
            yield s.entity(f"Choice {i}", rect((0, 0), (820, 44)), image(LIGHT), button(me, "choose"), parent="Choices", active=False)
            yield s.entity(f"Choice {i} Label", "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (-36 0) }", words("", 18, "Left"), parent=f"Choice {i}")
    s.prefab("Talk", *things())
    s.metas()


def main() -> None:
    bag()
    talk()
    for name in ("ayana.stats", "ayana.quests"):
        Package(name).metas()


if __name__ == "__main__":
    main()
