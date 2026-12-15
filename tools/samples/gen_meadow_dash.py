#!/usr/bin/env python3
"""Writes the Meadow Dash sample's project (docs/milestones/M3-G-sample-game-plan.md, D-192).

    python tools/samples/gen_meadow_dash.py

Writes samples/MeadowDash/project/: the art, sounds and font copied from samples/Sandbox (with their .meta files),
the animator and clips, the string tables, project.ayana, the prefabs and the scenes. The levels are the text maps
below. Scenes hold "{{script Name}}" and "{{method name}}" placeholders that tests/gameplay/run_parity.py (and
tools/samples/export_sample.py) turn into one language's script entries and method names.

Run it again after changing a map or a scene here; the output is the same every time.
"""

import hashlib
import os
import shutil

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SANDBOX = os.path.join(ROOT, "samples", "Sandbox", "Assets")
OUT = os.path.join(ROOT, "samples", "MeadowDash", "project")
ASSETS = os.path.join(OUT, "Assets")

COPIED = [
    "Textures/tileset.png", "Textures/player.png", "Textures/slime.png", "Textures/coin.png", "Textures/sky.png",
    "Audio/coin.wav", "Audio/hit.wav", "Audio/jump.wav", "Audio/music.wav",
    "Fonts/Inter-Regular.ttf", "Fonts/Inter-OFL.txt",
]

# --- The levels -------------------------------------------------------------------------------------------------
# One character per cell; the bottom row is y = -4. Columns start at x = 0.
#   #  ground (grass on top, dirt under it)     =  a wooden platform
#   P  the hero's start                          c  a coin           s  a slime (patrols 2 cells each way)
#   D  the door to the next level                f b r  a flower, a bush, a rock (decor)

LEVELS = {
    1: [  # Run, jump two gaps, pick up coins.
        "................................................",
        "................................................",
        "................................................",
        "................ccc.............................",
        "...............=====............................",
        "................................................",
        "..P.....c.c.c.........f......r..c.c.....b...D...",
        "######################...################..#####",
        "######################...################..#####",
        "######################...################..#####",
    ],
    2: [  # Slimes: knock them out with pebbles (or stomp them).
        "................................................",
        "................................................",
        "................................................",
        "..............ccc...............................",
        ".............=====..............................",
        "................................................",
        "..P....c.c.c.......s.......b.....s.....r..D.....",
        "######################...#######################",
        "######################...#######################",
        "######################...#######################",
    ],
    3: [  # Steps up and a slime to stomp.
        "................................................",
        "................................................",
        "................................................",
        "...........................c.c..................",
        "...................................ccc..........",
        "......................####.....................D",
        "..P.....c.c.....s....#####............s..#######",
        "###################..#####...###################",
        "###################..#####...###################",
        "###################..#####...###################",
    ],
}

TILE_GRASS, TILE_DIRT, TILE_GRASS_LEFT, TILE_GRASS_RIGHT, TILE_DEEP = 0, 1, 3, 4, 5
TILE_PLATFORM = (8, 9, 10)
TILE_DECOR = {"f": 16, "b": 17, "r": 18}
TILE_DOOR = 23


# --- Writing scenes ---------------------------------------------------------------------------------------------

def guid(*parts: str) -> str:
    return hashlib.md5("/".join(("meadow-dash",) + parts).encode()).hexdigest()


def meta_guid(path: str) -> str:
    with open(os.path.join(ASSETS, path + ".meta"), encoding="utf-8") as fh:
        for line in fh:
            if line.startswith("guid "):
                return line.split()[1]
    raise SystemExit(f"{path}.meta has no guid")


def ref(path: str) -> str:
    return f'@{meta_guid(path)} "{path}"'


def num(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):
        s = f"{v:.4f}".rstrip("0").rstrip(".")
        return s if s not in ("-0", "") else "0"
    return str(v)


def vec(*v) -> str:
    return "(" + " ".join(num(float(x)) for x in v) + ")"


def block(name: str, fields: dict) -> str:
    lines = [f"  {name} {{"]
    for k, v in fields.items():
        lines.append(f"    {k} {v}")
    lines.append("  }")
    return "\n".join(lines)


class Scene:
    def __init__(self, name: str):
        self.name = name
        self.entities = []

    def id(self, name: str) -> str:
        """The id an entity added with this name (or key) has, for references to it before it's added."""
        return guid(self.name, name)

    def add(self, name, *components, parent=None, tag="", active=True, pos=(0, 0, 0), scale=(1, 1, 1), key=None):
        gid = guid(self.name, key or name)
        head = [f"entity {gid} {{"]
        if parent:
            head.append(f"  parent {parent}")
        info = block("EntityInfo", {"name": f'"{name}"', "tag": f'"{tag}"', "active": num(active), "layer": "0"})
        transform = block("Transform", {"position": vec(*pos), "rotation": "(0 0 0 1)", "scale": vec(*scale)})
        self.entities.append("\n".join(head + [info, transform] + list(components) + ["}"]))
        return gid

    def prefab(self, name, path, source, parent=None, pos=(0, 0, 0), key=None):
        gid = guid(self.name, key or name)
        lines = [f"entity {gid} {{"]
        if parent:
            lines.append(f"  parent {parent}")
        lines += [f"  prefab {ref(path)}", f"  source {source}",
                  block("EntityInfo", {"name": f'"{name}"'}), block("Transform", {"position": vec(*pos)}), "}"]
        self.entities.append("\n".join(lines))
        return gid

    def text(self) -> str:
        return ("# Ayana scene (docs/DECISIONS.md D-034)\n# Written by tools/samples/gen_meadow_dash.py: change it there.\n"
                f"ayana-scene 2\nname \"{self.name}\"\n\n" + "\n\n".join(self.entities) + "\n")


def scripts(*names: str) -> str:
    return "  Scripts {\n    entries [\n" + "\n".join(f"{{{{script {n}}}}}" for n in names) + "\n    ]\n  }"


def sprite(texture, columns=1, rows=1, frame=0, count=1, fps=0, order=0, color=(1, 1, 1, 1)) -> str:
    return block("SpriteRenderer", {
        "enabled": "true", "texture": ref(texture), "columns": columns, "rows": rows, "firstFrame": frame,
        "frameCount": count, "fps": num(float(fps)), "color": vec(*color), "order": order, "flipX": "false",
        "blend": "Alpha", "emissive": "0", "brightness": "1", "pixelsPerUnit": "16"})


def body(kind="Dynamic", gravity=1.0) -> str:
    return block("RigidBody2D", {"enabled": "true", "type": kind, "gravityScale": num(float(gravity)),
                                 "linearDamping": "0", "fixedRotation": "true"})


def collider(shape, size=(1, 1), radius=0.5, offset=(0, 0), sensor=False, friction=0.0) -> str:
    return block("Collider2D", {"enabled": "true", "shape": shape, "size": vec(*size), "radius": num(float(radius)),
                                "offset": vec(*offset), "friction": num(float(friction)), "restitution": "0",
                                "density": "1", "sensor": num(sensor)})


def write(path: str, text: str) -> None:
    full = os.path.join(OUT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def write_meta(path: str) -> None:
    """A .meta for an asset written here, with a guid from its path (stable across runs)."""
    write("Assets/" + path + ".meta", f"ayana-meta 1\nguid {guid('asset', path)}\n")


# --- Prefabs ----------------------------------------------------------------------------------------------------

PREFAB_SOURCES = {}


def write_prefab(path: str, scene: Scene) -> None:
    write("Assets/" + path, scene.text())
    write_meta(path)
    PREFAB_SOURCES[path] = guid(scene.name, scene.name)  # the root, added with the scene's name


def prefabs() -> None:
    coin = Scene("Coin")
    coin.add("Coin", sprite("Textures/coin.png", 4, 1, 0, 4, 8, order=8),
             collider("Circle", radius=0.3, sensor=True), scripts("Coin"), tag="Coin")
    write_prefab("Prefabs/Coin.prefab", coin)

    slime = Scene("Slime")
    slime.add("Slime", sprite("Textures/slime.png", 2, 1, 0, 2, 3, order=9), body("Kinematic", 0),
              collider("Box", size=(0.8, 0.55), offset=(0, -0.225), friction=0.6), scripts("Slime"), tag="Enemy")
    write_prefab("Prefabs/Slime.prefab", slime)

    pebble = Scene("Pebble")
    pebble.add("Pebble", sprite("Textures/tileset.png", 8, 4, 18, order=11), body(gravity=0),
               collider("Circle", radius=0.3, sensor=True), scripts("Pebble"), tag="Pebble", scale=(0.5, 0.5, 1))
    write_prefab("Prefabs/Pebble.prefab", pebble)


# --- Levels -----------------------------------------------------------------------------------------------------

def tilemap_cells(rows: list) -> tuple:
    height = len(rows)
    solid = set()
    platforms = set()
    decor = []
    for r, line in enumerate(rows):
        y = height - 1 - r - 4
        for x, ch in enumerate(line):
            if ch == "#":
                solid.add((x, y))
            elif ch == "=":
                platforms.add((x, y))
            elif ch in TILE_DECOR:
                decor.append((x, y, TILE_DECOR[ch]))
    ground = []
    bottom = -4
    for (x, y) in sorted(solid, key=lambda c: (c[1], c[0])):
        if (x, y + 1) not in solid:
            left_open, right_open = (x - 1, y) not in solid, (x + 1, y) not in solid
            if left_open and not right_open:
                tile = TILE_GRASS_LEFT
            elif right_open and not left_open:
                tile = TILE_GRASS_RIGHT
            else:
                tile = TILE_GRASS
        else:
            tile = TILE_DEEP if y == bottom else TILE_DIRT
        ground.append((x, y, tile))
    for (x, y) in sorted(platforms, key=lambda c: (c[1], c[0])):
        left, right = (x - 1, y) in platforms, (x + 1, y) in platforms
        if left and right:
            tile = TILE_PLATFORM[1]
        elif right:
            tile = TILE_PLATFORM[0]
        elif left:
            tile = TILE_PLATFORM[2]
        else:
            tile = TILE_PLATFORM[1]
        ground.append((x, y, tile))
    return ground, decor


def cells_text(cells: list) -> str:
    parts = [f"{x} {y} {t}" for x, y, t in cells]
    lines = ["  ".join(parts[i:i + 16]) for i in range(0, len(parts), 16)]
    return "\n".join("          " + line for line in lines)


def tilemap(ground: list, decor: list) -> str:
    def layer(name, order, collision, cells):
        return (f"      {{\n        name \"{name}\"\n        order {order}\n        visible true\n"
                f"        collision {num(collision)}\n        cells [\n{cells_text(cells)}\n        ]\n      }}")
    return (f"  Tilemap {{\n    enabled true\n    tileset {ref('Textures/tileset.png')}\n    columns 8\n    rows 4\n"
            f"    layers [\n{layer('Ground', 0, True, ground)}\n{layer('Decor', 5, False, decor)}\n    ]\n"
            f"    activeLayer 0\n  }}")


def level(number: int) -> None:
    rows = LEVELS[number]
    s = Scene(f"Level{number}")
    ground, decor = tilemap_cells(rows)
    s.add("Level", tilemap(ground, decor), scripts("Level"), tag="Ground")
    height = len(rows)
    coins = s.add("Coins")
    enemies = s.add("Enemies")
    n_coin = n_slime = 0
    for r, line in enumerate(rows):
        y = height - 1 - r - 4
        for x, ch in enumerate(line):
            at = (x + 0.5, y + 0.5, 0)
            if ch == "P":
                s.add("Player", sprite("Textures/player.png", 6, 1, order=10), body(),
                      collider("Capsule", size=(0.5, 0.9), offset=(0, -0.05)),
                      block("Animator2D", {"enabled": "true", "animator": ref("Animations/hero.animator"), "speed": "1"}),
                      scripts("Player"), tag="Player", pos=at)
            elif ch == "c":
                n_coin += 1
                s.prefab(f"Coin ({n_coin})", "Prefabs/Coin.prefab", PREFAB_SOURCES["Prefabs/Coin.prefab"], coins, at)
            elif ch == "s":
                n_slime += 1
                s.prefab(f"Slime ({n_slime})", "Prefabs/Slime.prefab", PREFAB_SOURCES["Prefabs/Slime.prefab"], enemies,
                         at)
            elif ch == "D":
                s.add("Door", sprite("Textures/tileset.png", 8, 4, TILE_DOOR, order=4),
                      collider("Box", size=(0.8, 1), sensor=True), scripts("Door"), tag="Door", pos=at)
    camera = s.add("Game Camera", block("CameraComponent", {
        "enabled": "true", "mode": "Orthographic2D", "viewHeight": "11", "pixelsPerUnit": "16", "pixelPerfect": "true",
        "fovYDegrees": "60", "nearPlane": "0.05", "farPlane": "500", "ambientColor": "(1 1 1)", "bloomStrength": "0",
        "bloomSpread": "0.7"}), scripts("CameraFollow"), tag="MainCamera", pos=(8, 1.5, 0))
    s.add("Sky", sprite("Textures/sky.png", order=-100), parent=camera, scale=(2, 2, 1))
    write(f"Assets/Scenes/Level{number}.scene", s.text())
    write_meta(f"Scenes/Level{number}.scene")


# --- Game UI ----------------------------------------------------------------------------------------------------
# Canvases are 640 x 360 units, scaled with the screen. Colors are the game's own (not the editor's theme).

INK = (0.98, 0.97, 0.92, 1)
SHADOW = (0.05, 0.08, 0.12, 0.8)
PANEL = (0.1, 0.13, 0.2, 0.92)
BUTTON = (0.27, 0.52, 0.35, 1)
TRACK = (0.16, 0.2, 0.28, 1)
FILL = (0.98, 0.78, 0.3, 1)


def canvas(order: int, first=None) -> str:
    fields = {"resolution": "(640 360)", "order": order}
    if first:
        fields["firstSelected"] = first
    return block("UiCanvas", fields)


def rect(pos=(0, 0), size=(100, 30), anchor=(0.5, 0.5), pivot=(0.5, 0.5)) -> str:
    return block("UiRect", {"anchorMin": vec(*anchor), "anchorMax": vec(*anchor), "pivot": vec(*pivot),
                            "position": vec(*pos), "size": vec(*size)})


def fill_rect(inset=(0, 0)) -> str:
    return block("UiRect", {"anchorMin": "(0 0)", "anchorMax": "(1 1)", "pivot": "(0.5 0.5)", "position": "(0 0)",
                            "size": vec(*inset)})


def image(color) -> str:
    return block("UiImage", {"color": vec(*color)})


def label(text: str, key: str = "", size=16, align="Center", valign="Middle", color=INK) -> str:
    fields = {"text": f'"{text}"'}
    if key:
        fields["key"] = f'"{key}"'
    fields.update({"size": num(float(size)), "color": vec(*color), "align": align, "verticalAlign": valign,
                   "wrap": "false", "shadowColor": vec(*SHADOW), "shadowOffset": "(1 1)"})
    return block("UiText", fields)


def call(target: str, method: str) -> str:
    return f'{{ target {target} method "{{{{method {method}}}}}" }}'


def button(target: str, method: str) -> str:
    return block("UiButton", {"normalColor": "(1 1 1 1)", "hoverColor": "(1 1 0.85 1)",
                              "pressedColor": "(0.75 0.75 0.7 1)", "focusedColor": "(1 0.92 0.6 1)",
                              "hoverScale": "1.04", "focusedScale": "1.04", "onClick": call(target, method)})


def add_button(s: Scene, name: str, text: str, key: str, target: str, method: str, parent: str, pos, size=(200, 32),
               active=True) -> str:
    gid = s.add(name, rect(pos, size), image(BUTTON), button(target, method), parent=parent, active=active)
    s.add(f"{name} Label", fill_rect(), label(text, key), parent=gid)
    return gid


def add_slider(s: Scene, name: str, target: str, method: str, parent: str, pos, size=(220, 12), anchor=(0.5, 0.5),
               pivot=(0.5, 0.5)) -> str:
    fill, handle = s.id(f"{name} Fill"), s.id(f"{name} Handle")
    gid = s.add(name, rect(pos, size, anchor, pivot), image(TRACK), block("UiButton", {}),
                block("UiSlider", {"value": "1", "fill": fill, "handle": handle,
                                   "onValueChanged": call(target, method)}), parent=parent)
    s.add(f"{name} Fill", fill_rect(), image(FILL), parent=gid)
    s.add(f"{name} Handle", rect((0, 0), (10, 22), (0, 0.5), (0, 0.5)), image(INK), parent=gid)
    return gid


def add_toggle(s: Scene, name: str, text: str, key: str, target: str, method: str, parent: str, pos) -> str:
    check = s.id(f"{name} Check")
    gid = s.add(name, rect(pos, (300, 28)), image((1, 1, 1, 0)), block("UiButton", {}),
                block("UiToggle", {"isOn": "false", "checkmark": check, "onValueChanged": call(target, method)}),
                parent=parent)
    box = s.add(f"{name} Box", rect((0, 0), (22, 22), (0, 0.5), (0, 0.5)), image(TRACK), parent=gid)
    s.add(f"{name} Check", fill_rect((-8, -8)), image(FILL), parent=box)
    s.add(f"{name} Label", block("UiRect", {"anchorMin": "(0 0)", "anchorMax": "(1 1)", "pivot": "(0.5 0.5)",
                                            "position": "(18 0)", "size": "(-36 0)"}),
          label(text, key, align="Left"), parent=gid)
    return gid


def menu_scene() -> None:
    s = Scene("Menu")
    menu = s.add("Main Menu", scripts("Menu"))
    camera = s.add("Menu Camera", block("CameraComponent", {
        "enabled": "true", "mode": "Orthographic2D", "viewHeight": "11", "pixelsPerUnit": "16", "pixelPerfect": "true",
        "ambientColor": "(1 1 1)"}), tag="MainCamera")
    s.add("Sky", sprite("Textures/sky.png", order=-100), parent=camera, scale=(2, 2, 1))
    ui = s.add("Menu UI", canvas(10, s.id("New Game")))
    s.add("Title", rect((0, 70), (600, 60), (0.5, 0)), label("Meadow Dash", "menu.title", 44), parent=ui)
    for i, (name, text, key, method) in enumerate([
            ("Continue", "Continue", "menu.continue", "continue_game"),
            ("New Game", "New Game", "menu.new_game", "new_game"),
            ("Settings", "Settings", "menu.settings", "open_settings"),
            ("Quit", "Quit", "menu.quit", "quit")]):
        add_button(s, name, text, key, menu, method, ui, (0, -40 + i * 42))
    s.add("Hint", rect((0, -24), (600, 24), (0.5, 1)),
          label("A/D to run, Space to jump, click to throw a pebble", "menu.hint", 13), parent=ui)
    write("Assets/Scenes/Menu.scene", s.text())
    write_meta("Scenes/Menu.scene")


def hud_scene() -> None:
    s = Scene("Hud")
    hud = s.add("Game HUD", scripts("Hud"))
    ui = s.add("HUD", canvas(10))
    s.add("Score", rect((16, 14), (200, 24), (0, 0), (0, 0)), label("Score: 0", size=18, align="Left"), parent=ui)
    s.add("Lives", rect((16, 40), (200, 24), (0, 0), (0, 0)), label("Lives: 3", size=18, align="Left"), parent=ui)
    s.add("Level Name", rect((0, 14), (300, 24), (0.5, 0), (0.5, 0)), label("Level 1", size=18), parent=ui)
    s.add("Banner", rect((0, 0), (600, 80)), label("You win!", "hud.win", 48), parent=ui, active=False)
    pause = s.add("Pause Menu", canvas(20, s.id("Resume")), active=False)
    s.add("Pause Shade", fill_rect(), image((0, 0, 0, 0.45)), parent=pause)
    s.add("Pause Title", rect((0, -80), (300, 40)), label("Paused", "pause.title", 32), parent=pause)
    add_button(s, "Resume", "Resume", "pause.resume", hud, "resume", pause, (0, -20))
    add_button(s, "Pause Settings", "Settings", "pause.settings", hud, "open_settings", pause, (0, 22))
    add_button(s, "Quit To Menu", "Quit to menu", "pause.quit", hud, "quit_to_menu", pause, (0, 64))
    write("Assets/Scenes/Hud.scene", s.text())
    write_meta("Scenes/Hud.scene")


def settings_scene() -> None:
    s = Scene("Settings")
    menu = s.add("Settings Menu", scripts("Settings"))
    ui = s.add("Settings UI", canvas(30, s.id("Master Volume")))
    s.add("Settings Shade", fill_rect(), image((0, 0, 0, 0.35)), parent=ui)
    panel = s.add("Settings Panel", rect((0, 0), (420, 320)), image(PANEL), parent=ui)
    s.add("Settings Title", rect((0, 24), (400, 36), (0.5, 0)), label("Settings", "settings.title", 26), parent=panel)
    for i, (name, text, key, method) in enumerate([
            ("Master Volume", "Volume", "settings.master", "master_volume"),
            ("Music Volume", "Music", "settings.music", "music_volume"),
            ("Effects Volume", "Effects", "settings.effects", "effects_volume")]):
        y = 66 + i * 34
        s.add(f"{name} Text", rect((24, y), (140, 24), (0, 0), (0, 0.5)), label(text, key, align="Left"), parent=panel)
        add_slider(s, name, menu, method, panel, (-24, y), (220, 12), (1, 0), (1, 0.5))  # at the panel's right
    add_toggle(s, "Fullscreen", "Fullscreen", "settings.fullscreen", menu, "fullscreen", panel, (0, 12))
    add_button(s, "Language", "Language: English", "settings.language", menu, "next_language", panel, (0, 48),
               (300, 30))
    add_button(s, "Rebind Jump", "Jump: space", "", menu, "rebind_jump", panel, (0, 84), (300, 30))
    add_button(s, "Back", "Back", "settings.back", menu, "back", panel, (0, 128), (140, 30))
    write("Assets/Scenes/Settings.scene", s.text())
    write_meta("Scenes/Settings.scene")


STRINGS = {
    "en": [
        ("menu.title", "Meadow Dash"), ("menu.continue", "Continue"), ("menu.new_game", "New Game"),
        ("menu.settings", "Settings"), ("menu.quit", "Quit"),
        ("menu.hint", "A/D to run, Space to jump, click to throw a pebble"),
        ("hud.score", "Score"), ("hud.lives", "Lives"), ("hud.level", "Level"), ("hud.win", "You win!"),
        ("pause.title", "Paused"), ("pause.resume", "Resume"), ("pause.settings", "Settings"),
        ("pause.quit", "Quit to menu"),
        ("settings.title", "Settings"), ("settings.master", "Volume"), ("settings.music", "Music"),
        ("settings.effects", "Effects"), ("settings.fullscreen", "Fullscreen"),
        ("settings.language", "Language: English"), ("settings.jump", "Jump:"),
        ("settings.press_key", "Press a key for Jump..."), ("settings.back", "Back"),
    ],
    "pt": [
        ("menu.title", "Meadow Dash"), ("menu.continue", "Continuar"), ("menu.new_game", "Novo jogo"),
        ("menu.settings", "Definições"), ("menu.quit", "Sair"),
        ("menu.hint", "A/D para correr, Espaço para saltar, clique para atirar uma pedra"),
        ("hud.score", "Pontos"), ("hud.lives", "Vidas"), ("hud.level", "Nível"), ("hud.win", "Ganhaste!"),
        ("pause.title", "Pausa"), ("pause.resume", "Continuar"), ("pause.settings", "Definições"),
        ("pause.quit", "Sair para o menu"),
        ("settings.title", "Definições"), ("settings.master", "Volume"), ("settings.music", "Música"),
        ("settings.effects", "Efeitos"), ("settings.fullscreen", "Ecrã inteiro"),
        ("settings.language", "Idioma: Português"), ("settings.jump", "Saltar:"),
        ("settings.press_key", "Prima uma tecla para Saltar..."), ("settings.back", "Voltar"),
    ],
}


def strings() -> None:
    for code, pairs in STRINGS.items():
        write(f"Assets/Localization/{code}.strings",
              "# Ayana strings (D-191)\n" + "".join(f"{k} = {v}\n" for k, v in pairs))
        write_meta(f"Localization/{code}.strings")


# --- Animation, strings, settings --------------------------------------------------------------------------------

def animation() -> None:
    clips = {
        "idle": "grid = 6 1\nframes = 0\nfps = 1\nloop = true\n",
        "run": "grid = 6 1\nframes = 1-4\nfps = 10\nloop = true\nevent = 0 step\nevent = 2 step\n",
        "jump": "grid = 6 1\nframes = 5\nfps = 1\nloop = true\n",
    }
    for name, text in clips.items():
        write(f"Assets/Animations/{name}.anim", "# Ayana animation clip (D-190)\n" + text)
        write_meta(f"Animations/{name}.anim")
    write("Assets/Animations/hero.animator", "\n".join([
        "# Ayana animator (D-190)",
        "param = speed float 0",
        "param = grounded bool true",
        "state = Idle 1 Animations/idle.anim",
        "state = Run 1 Animations/run.anim",
        "state = Jump 1 Animations/jump.anim",
        "start = Idle",
        "transition = Idle -> Run : speed > 0.1, grounded",
        "transition = Run -> Idle : speed <= 0.1",
        "transition = Idle -> Jump : !grounded",
        "transition = Run -> Jump : !grounded",
        "transition = Jump -> Idle : grounded",
    ]) + "\n")
    write_meta("Animations/hero.animator")


def project() -> None:
    write("project.ayana", "\n".join([
        "# Ayana project settings (key = value)",
        "name = Meadow Dash",
        "start_scene = Scenes/Menu.scene",
        "engine_version = 0.1.0",
        "targets = macOS, Windows, Linux",
        "language = en",
        "action.jump = button: space, w, up, pad_a",
        "action.fire = button: mouse_left, pad_right_trigger",
        "action.pause = button: escape, pad_start",
    ]) + "\n")


def copy_assets() -> None:
    for path in COPIED:
        for suffix in ("", ".meta"):
            dst = os.path.join(ASSETS, path + suffix)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(os.path.join(SANDBOX, path + suffix), dst)


def main() -> None:
    copy_assets()
    animation()
    project()
    prefabs()
    for n in LEVELS:
        level(n)
    strings()
    menu_scene()
    hud_scene()
    settings_scene()
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
