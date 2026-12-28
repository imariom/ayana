"""What the generators of Milestone 6's samples share: scene text, pictures, scripts and a project's files, the same every time."""

import hashlib
import math
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def num(v) -> str:
    s = f"{float(v):.4f}".rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def vec(*v) -> str:
    return "(" + " ".join(num(x) for x in v) + ")"


def turn(axis, degrees):
    """A rotation around an axis that's one long."""
    s = math.sin(math.radians(degrees) / 2)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(math.radians(degrees) / 2))


def png(width: int, height: int, pixel) -> bytes:
    """A picture of `pixel(x, y)`: red, green, blue and alpha, 0 to 255, from the top left."""
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def part(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + part(b"IDAT", zlib.compress(rows, 9)) + part(b"IEND", b""))


def rect(position, size, anchor=(0.5, 0.5), pivot=(0.5, 0.5)) -> str:
    return f"  UiRect {{ anchorMin {vec(*anchor)} anchorMax {vec(*anchor)} pivot {vec(*pivot)} position {vec(*position)} size {vec(*size)} }}"


def words(text: str, size=20, align="Center", color=(1, 1, 1, 0.9)) -> str:
    text = text.replace("\n", "\\n")
    return (f'  UiText {{ text "{text}" size {num(size)} color {vec(*color)} align {align} verticalAlign Middle '
            "shadowColor (0 0 0 0.6) shadowOffset (1 1) }")


class Sample:
    """One sample: `Sample("Hexfield")` is written to samples/Hexfield, or to where AYANA_HEXFIELD_OUT says."""

    def __init__(self, name: str):
        self.name, self.seed = name, name.lower()
        self.out = os.environ.get(f"AYANA_{name.upper()}_OUT") or os.path.join(ROOT, "samples", name)

    def guid(self, *parts: str) -> str:
        return hashlib.md5("/".join((self.seed,) + parts).encode()).hexdigest()

    def entity(self, name: str, *components: str, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0, 1), parent="", tag="", active=True) -> str:
        pos = tuple(pos) + (0,) * (3 - len(pos))
        info = f'name "{name}"' + (f' tag "{tag}"' if tag else "") + ("" if active else " active false")
        return "\n".join([f"entity {self.guid(name)} {{"] + ([f"  parent {self.guid(parent)}"] if parent else [])
                         + [f"  EntityInfo {{ {info} }}", f"  Transform {{ position {vec(*pos)} rotation {vec(*rot)} scale {vec(*scale)} }}", *components, "}"])

    def asset(self, path: str) -> str:
        """How a component refers to a file."""
        return f'@{self.guid("asset", path)} "{path}"'

    def script(self, name: str, **properties) -> str:
        made = []
        for key, value in properties.items():
            kind, said = ("Bool", f"bool {str(value).lower()}") if isinstance(value, bool) else ("Number", f"number {num(value)}")
            made.append(f'{{ name "{key}" type {kind} {said} }}')
        return f'  Scripts {{ entries [ {{ id {self.guid("script", name)} language Lua path "Scripts/{name}.lua" className "" enabled true properties [ {" ".join(made)} ] }} ] }}'

    def scene(self, *things: str, name="Main") -> None:
        self.file(f"Scenes/{name}.scene", "# Ayana scene (docs/DECISIONS.md D-034)\n"
                  f'# Written by tools/samples/gen_{self.seed}.py: change it there.\nayana-scene 2\nname "{name}"\n\n' + "\n\n".join(things) + "\n")

    def write(self, path: str, data) -> None:
        full = os.path.join(self.out, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as fh:
            fh.write(data.encode("utf-8") if isinstance(data, str) else data)

    def file(self, path: str, data, settings="") -> None:
        """A file in Assets, with its .meta."""
        self.write(f"Assets/{path}", data)
        self.write(f"Assets/{path}.meta", f"ayana-meta 1\nguid {self.guid('asset', path)}\n{settings}")

    def font(self) -> None:
        """The font that text is written in, with its license."""
        for font in ("Inter-Regular.ttf", "Inter-OFL.txt"):
            with open(os.path.join(ROOT, "samples", "Sandbox", "Assets", "Fonts", font), "rb") as fh:
                self.file(f"Fonts/{font}", fh.read())

    def explorer(self) -> None:
        """The character of The Lost Gate: 1.5 high, with the clips Idle, Walk, Run and Jump. It looks along +Z."""
        with open(os.path.join(ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb"), "rb") as fh:
            self.file("Models/explorer.glb", fh.read())

    def project(self, settings="") -> None:
        self.write("project.ayana", f"# Ayana project settings (key = value)\nname = {self.name}\nstart_scene = Scenes/Main.scene\n"
                   f"engine_version = 0.1.0\ntargets = macOS, Windows, Linux\nlayer.0 = Default\n{settings}")
        print(f"wrote {self.out}")
