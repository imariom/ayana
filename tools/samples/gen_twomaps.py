#!/usr/bin/env python3
"""Writes the Two Maps sample (TODO 6.3, D-376): a meadow made as a Tiled map and the caves behind it made as an LDtk world, side by side in one scene.
Both have their tiles from the same picture, and their objects are the project's own prefabs: coins, and slimes with a speed of their own.

    python tools/samples/gen_twomaps.py

Writes samples/TwoMaps/. Run it again after changing something here; the output is the same every time. Changing a map in its own program is fine too,
but the next run writes over it.
"""

import json
import math
import random
from xml.sax.saxutils import quoteattr

from kit import ROOT, Sample, png, rect, vec, words

s = Sample("TwoMaps")
T, COLUMNS, ROWS = 16, 8, 3

# The tiles, by their place in the picture.
(GRASS_LEFT, GRASS, GRASS_RIGHT, EARTH, STONES, PLANK, UP, DOWN,
 ROCK, ROCK_TOP, CRACKED, BACK, BACK_DARK, CRYSTAL, HANGING, MUSHROOM,
 FLOWER, TUFT, BUSH_LEFT, BUSH_RIGHT, SIGN, FENCE, ROCK_UNDER, POSY) = range(24)


def tiles() -> bytes:
    rng = random.Random(5)
    px = [[(0, 0, 0, 0)] * (T * COLUMNS) for _ in range(T * ROWS)]

    def paint(tile, color):
        """`color(x, y)` for each of its pixels, or None to leave it."""
        for y in range(T):
            for x in range(T):
                c = color(x, y)
                if c:
                    px[tile // COLUMNS * T + y][tile % COLUMNS * T + x] = (*c, 255)
    noise = [[rng.random() for _ in range(T)] for _ in range(T)]
    leaf, light, dark = (96, 170, 84), (132, 200, 96), (62, 124, 74)

    def earth(x, y):
        n = noise[y][x]
        return (138, 96, 66) if n < 0.86 else (118, 80, 58) if n < 0.95 else (160, 116, 80)

    def grass(depth):  # how far below the grass's edge
        return light if depth < 1 else leaf if depth < 3.4 else None

    def ground(left, right):
        def f(x, y):
            cut = 0
            if left:
                cut = max(cut, 3 - x)
            if right:
                cut = max(cut, x - 12)
            if y < cut:
                return None
            rough = 4 + (x * 5 % 7 < 3) + (x * 3 % 5 < 2)
            return light if y - cut < 1 else leaf if y < rough else dark if y < rough + 1 else earth(x, y)
        return f
    paint(GRASS_LEFT, ground(True, False)); paint(GRASS, ground(False, False)); paint(GRASS_RIGHT, ground(False, True)); paint(EARTH, earth)
    paint(STONES, lambda x, y: next(((172, 160, 148) if (x - a) + (y - b) < 0 else (140, 128, 120) for a, b, r in ((4, 5, 2.4), (11, 10, 3.1), (12, 3, 1.5)) if (x - a) ** 2 + (y - b) ** 2 < r * r), earth(x, y)))
    paint(PLANK, lambda x, y: None if y > 5 else (92, 58, 40) if y in (5,) or x in (0, 15) and y > 0 else (206, 152, 96) if y == 0 else (178, 122, 74))

    def slope(up):
        def f(x, y):
            edge = 15 - x if up else x
            if y < edge:
                return None
            return grass(y - edge) or (dark if y - edge < 4.6 else earth(x, y))
        return f
    paint(UP, slope(True)); paint(DOWN, slope(False))

    def rock(x, y, base=(92, 92, 116)):
        brick = (x + (4 if y // 8 % 2 else 0)) % 8
        k = 0.72 if y % 8 == 7 or brick == 7 else 1.12 if y % 8 == 0 or brick == 0 else 1.0
        k *= 0.96 + 0.08 * noise[y][x]
        return tuple(int(c * k) for c in base)
    paint(ROCK, rock)
    paint(ROCK_TOP, lambda x, y: (120, 196, 170) if y == 0 else (74, 146, 136) if y < 2 + (x * 5 % 7 < 3) else rock(x, y))
    paint(ROCK_UNDER, lambda x, y: None if y > 13 + (x * 3 % 5 < 2) else rock(x, y))
    paint(CRACKED, lambda x, y: (52, 52, 72) if abs(x - 8 - 2.5 * math.sin(y * 0.9)) < 0.8 and 2 < y < 13 else rock(x, y))
    paint(BACK, lambda x, y: rock(x, y, (46, 46, 66)))
    paint(BACK_DARK, lambda x, y: rock(x, y, (38, 38, 57)))

    def crystal(x, y):
        for cx, tall, wide in ((8, 14, 2.6), (4, 8, 1.8), (12, 9, 1.9)):
            up = 15 - y
            w = wide * min(1, (tall - up) / 4)
            if up < tall and abs(x + 0.5 - cx) < w:
                return (188, 240, 250) if x + 0.5 < cx else (92, 184, 226)
        return None
    paint(CRYSTAL, crystal)
    paint(HANGING, lambda x, y: crystal(x, 15 - y))
    paint(MUSHROOM, lambda x, y: (236, 226, 204) if 7 <= x <= 8 and y > 9 else ((250, 236, 220) if (x, y) in ((6, 8), (9, 7), (10, 9)) else (206, 84, 84)) if ((x - 7.5) / 5) ** 2 + ((y - 10) / 5) ** 2 < 1 and y < 11 else None)
    stem = (70, 136, 76)
    paint(FLOWER, lambda x, y: (252, 214, 96) if (x, y) in ((7, 7), (8, 7), (7, 8), (8, 8)) else (240, 246, 250) if abs(x - 7.5) + abs(y - 7.5) < 3.2 else stem if x == 8 and y > 9 else None)
    paint(POSY, lambda x, y: (236, 110, 130) if (x - 5) ** 2 + (y - 9) ** 2 < 5 or (x - 11) ** 2 + (y - 11) ** 2 < 4 else stem if x == 5 and y > 10 or x == 11 and y > 12 else None)
    paint(TUFT, lambda x, y: light if y > 15 - (3 + (x * 7 % 5)) * (1 if x % 2 else 0.4) and 2 <= x <= 13 else None)
    for tile, cx in ((BUSH_LEFT, 16), (BUSH_RIGHT, 0)):
        paint(tile, lambda x, y, cx=cx: next((light if (y + 0.5 - by) < -r * 0.45 else leaf if (y + 0.5 - by) < r * 0.35 else dark for bx, by, r in ((-7, 11, 5.6), (0, 8.5, 7), (7, 11.5, 5.4)) if (x + 0.5 - cx - bx) ** 2 + (y + 0.5 - by) ** 2 < r * r), None))
    paint(SIGN, lambda x, y: (92, 58, 40) if 7 <= x <= 8 and y > 9 else (58, 40, 34) if 3 <= y <= 9 and 2 <= x <= 13 and (y in (3, 9) or x in (2, 13) or y == 6 and 4 <= x <= 10 or x + abs(y - 6) == 11 and x > 7) else (206, 152, 96) if 3 < y < 9 and 2 < x < 13 else None)
    paint(FENCE, lambda x, y: (206, 152, 96) if x % 8 in (2, 3, 4) and y > 4 + abs(x % 8 - 3) else (178, 122, 74) if y in (8, 9, 12, 13) else None)
    return png(T * COLUMNS, T * ROWS, lambda x, y: px[y][x])


# --- The meadow, in Tiled ---

WIDE, HIGH = 44, 14
# The height of the ground in each column; "/" and "\" stand on it.
HEIGHT = [3] * 8 + [3] + [4] * 6 + [0] * 3 + [4] * 6 + [3] + [3] * 5 + [3] + [4] * 3 + [4] + [5] * 2 + [4] + [4] * 6
SLOPES = {8: UP, 24: DOWN, 30: UP, 34: UP, 37: DOWN}


def meadow() -> str:
    assert len(HEIGHT) == WIDE
    ground, plants, planks = [[[0] * WIDE for _ in range(HIGH)] for _ in range(3)]
    rng = random.Random(8)

    def put(layer, x, up, tile):
        layer[HIGH - 1 - up][x] = tile + 1
    for x, high in enumerate(HEIGHT):
        for up in range(high):
            top = up == high - 1 and x not in SLOPES
            left, right = x == 0 or HEIGHT[x - 1] >= high or x - 1 in SLOPES, x == WIDE - 1 or HEIGHT[x + 1] >= high or x + 1 in SLOPES
            put(ground, x, up, (GRASS if left and right else GRASS_LEFT if right else GRASS_RIGHT) if top else STONES if rng.random() < 0.12 else EARTH)
        if x in SLOPES:
            put(ground, x, high, SLOPES[x])
    for x, tile in ((1, BUSH_LEFT), (2, BUSH_RIGHT), (4, SIGN), (6, TUFT), (10, FLOWER), (12, POSY), (13, TUFT), (19, FLOWER), (21, BUSH_LEFT), (22, BUSH_RIGHT), (26, POSY), (28, TUFT), (31, FLOWER), (33, TUFT),
                    (35, POSY), (39, FENCE), (40, FENCE), (42, TUFT)):
        put(plants, x, HEIGHT[x], tile)
    for x0, count, up in ((15, 3, 6), (19, 3, 9), (24, 3, 7)):
        for i in range(count):
            put(planks, x0 + i, up, PLANK)

    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           f'<map version="1.10" tiledversion="1.11.0" orientation="orthogonal" renderorder="right-down" width="{WIDE}" height="{HIGH}" tilewidth="{T}" tileheight="{T}" infinite="0" nextlayerid="6" nextobjectid="40">',
           ' <tileset firstgid="1" source="tiles.tsx"/>']
    for n, (name, cells) in enumerate((("Plants", plants), ("Solid Ground", ground), ("Solid Planks", planks))):
        out += [f' <layer id="{n + 1}" name="{name}" width="{WIDE}" height="{HIGH}">']
        if name.startswith("Solid"):
            out += ['  <properties>', '   <property name="collision" type="bool" value="true"/>', '  </properties>']
        out += ['  <data encoding="csv">', ",\n".join(",".join(map(str, row)) for row in cells), "</data>", " </layer>"]
    out += [' <objectgroup id="4" name="Things">']
    n = 0
    for kind, places in (("Coin", [(6, 4), (10, 5.4), (12, 5.4), (16, 8), (19.5, 11), (20.5, 11), (21.5, 11), (25.5, 9), (29, 4), (35.5, 7)]), ("Slime", [(21, 4), (32.5, 4)])):
        for x, up in places:
            n += 1
            out += [f'  <object id="{n}" name={quoteattr(f"{kind} {n}")} type="{kind}" x="{(x + 0.5) * T:g}" y="{(HIGH - up - 0.5) * T:g}">']
            if kind == "Slime":
                out += ['   <properties>', f'    <property name="speed" type="float" value="{1.2 if x < 30 else 2}"/>', '   </properties>']
            out += ["   <point/>", "  </object>"]
    return "\n".join(out + [" </objectgroup>", "</map>"]) + "\n"


def tileset() -> str:
    """The slopes' collision shapes are drawn on their tiles, as in Tiled's tileset editor."""
    def triangle(tile, points):
        return f' <tile id="{tile}">\n  <objectgroup draworder="index" id="2">\n   <object id="1" x="0" y="{T}">\n    <polygon points="{points}"/>\n   </object>\n  </objectgroup>\n </tile>'
    return "\n".join(['<?xml version="1.0" encoding="UTF-8"?>',
                      f'<tileset version="1.10" tiledversion="1.11.0" name="tiles" tilewidth="{T}" tileheight="{T}" tilecount="{COLUMNS * ROWS}" columns="{COLUMNS}">',
                      f' <image source="tiles.png" width="{T * COLUMNS}" height="{T * ROWS}"/>',
                      triangle(UP, f"0,0 {T},-{T} {T},0"), triangle(DOWN, f"0,0 0,-{T} {T},0"), "</tileset>"]) + "\n"


# --- The caves, in LDtk ---

# '#': rock. '=': a plank. 'o': a coin. 'S': a slime. 'E': the way out. '*': crystals, "'": hanging ones, 'm': a mushroom.
HALL = """
####################################
####################################
####################################
####################################
#####'      ######      '      #####
             '##'                   
        o            o              
        ==    ==    ==              
 o                         o o      
         m  S      *    #      *  m 
##########################==########
####################################
####################################
####################################
"""
SHAFT = """
                          
                          
                          
###############           
###############        E  
###############       ####
####     '     '      ####
####              o   ####
####             ===  ####
####         o        ####
####         ==       ####
          o           ####
          ==          ####
      o               ####
      ===             ####
  *  S        m     * ####
##########################
##########################
##########################
##########################
"""
SOLID = "#="


def caves() -> str:
    """An LDtk 1.5.3 project, with what its format asks for (https://ldtk.io/json)."""
    def iid(*of) -> str:
        h = s.guid("ldtk", *map(str, of))
        return f"{h[:8]}-{h[8:12]}-11ee-{h[16:20]}-{h[20:32]}"
    tilesheet, walls, ground, back, things, coin, slime, way_out, speed = range(1, 10)
    rel = "tiles.png"

    def layer_def(uid, name, kind, **more):
        return {"__type": kind, "identifier": name, "type": kind, "uid": uid, "doc": None, "uiColor": None, "gridSize": T, "guideGridWid": 0, "guideGridHei": 0, "displayOpacity": 1, "inactiveOpacity": 0.6,
                "hideInList": False, "hideFieldsWhenInactive": True, "canSelectWhenInactive": True, "renderInWorldView": True, "pxOffsetX": 0, "pxOffsetY": 0, "parallaxFactorX": 0, "parallaxFactorY": 0,
                "parallaxScaling": True, "requiredTags": [], "excludedTags": [], "autoTilesKilledByOtherLayerUid": None, "uiFilterTags": [], "useAsyncRender": False, "intGridValues": [], "intGridValuesGroups": [],
                "autoRuleGroups": [], "autoSourceLayerDefUid": None, "tilesetDefUid": tilesheet if kind == "Tiles" else None, "tilePivotX": 0, "tilePivotY": 0, "biomeFieldUid": None, **more}

    def entity_def(uid, name, color, size, fields=(), **more):
        return {"identifier": name, "uid": uid, "tags": [], "exportToToc": False, "allowOutOfBounds": False, "doc": None, "width": size[0], "height": size[1], "resizableX": False, "resizableY": False,
                "minWidth": None, "maxWidth": None, "minHeight": None, "maxHeight": None, "keepAspectRatio": False, "tileOpacity": 1, "fillOpacity": 0.5, "lineOpacity": 1, "hollow": False, "color": color,
                "renderMode": "Rectangle", "showName": True, "tilesetId": None, "tileRenderMode": "FitInside", "tileRect": None, "uiTileRect": None, "nineSliceBorders": [], "maxCount": 0, "limitScope": "PerLevel",
                "limitBehavior": "MoveLastOne", "pivotX": 0.5, "pivotY": 0.5, "fieldDefs": list(fields), **more}
    speed_def = {"identifier": "speed", "doc": "How fast it walks", "__type": "Float", "uid": speed, "type": "F_Float", "isArray": False, "canBeNull": False, "arrayMinLength": None, "arrayMaxLength": None,
                 "editorDisplayMode": "NameAndValue", "editorDisplayScale": 1, "editorDisplayPos": "Above", "editorLinkStyle": "StraightArrow", "editorDisplayColor": None, "editorAlwaysShow": False,
                 "editorShowInWorld": True, "editorCutLongValues": True, "editorTextSuffix": None, "editorTextPrefix": None, "useForSmartColor": False, "exportToToc": False, "searchable": False, "min": 0, "max": 10,
                 "regex": None, "acceptFileTypes": None, "defaultOverride": {"id": "V_Float", "params": [1.5]}, "textLanguageMode": None, "symmetricalRef": False, "autoChainRef": True, "allowOutOfLevelRef": True,
                 "allowedRefs": "OnlySame", "allowedRefsEntityUid": None, "allowedRefTags": [], "tilesetUid": None}
    layer_defs = [layer_def(things, "Things", "Entities"),
                  layer_def(walls, "Walls", "IntGrid", intGridValues=[{"value": 1, "identifier": "walls", "color": "#5C5C74", "tile": None, "groupUid": 0}]),
                  layer_def(ground, "Ground", "Tiles"), layer_def(back, "Back", "Tiles")]
    colors = {coin: "#F6D768", slime: "#78B159", way_out: "#8FCBE6"}
    entity_defs = [entity_def(coin, "Coin", colors[coin], (T, T)), entity_def(slime, "Slime", colors[slime], (T, T), [speed_def]), entity_def(way_out, "Exit", colors[way_out], (T, T * 2), resizableX=True, resizableY=True)]

    def level(uid, name, drawing, wx, wy, beside):
        rows = drawing.strip("\n").split("\n")
        wide, high = max(map(len, rows)), len(rows)
        rows = [r.ljust(wide) for r in rows]
        rng = random.Random(uid)

        def at(x, y):
            return rows[y][x] if 0 <= x < wide and 0 <= y < high else "#"
        roof = [next((y for y in range(high) if at(x, y) == "#"), high) for x in range(wide)]  # the first rock from above: over it is the sky
        if name == "Shaft":
            roof[15:22] = [6] * 7  # the way up: rock behind it, too
        drawn, behind, values, found = [], [], [], []

        def tile(into, x, y, t, flip=0):
            into.append({"px": [x * T, y * T], "src": [t % COLUMNS * T, t // COLUMNS * T], "f": flip, "t": t, "d": [y * wide + x], "a": 1})
        for y in range(high):
            for x in range(wide):
                c = at(x, y)
                values.append(1 if c in SOLID else 0)
                outside = y < roof[x]
                if c == "#":
                    above = at(x, y - 1)
                    tile(drawn, x, y, (GRASS if y - 1 < roof[x] and roof[x] == y else ROCK_TOP) if above not in "#" and y else GRASS if y == 0 else ROCK_UNDER if at(x, y + 1) not in "#" else CRACKED if rng.random() < 0.1 else ROCK)
                elif c == "=":
                    tile(drawn, x, y, PLANK)
                elif c in "*'m":
                    tile(drawn, x, y, {"*": CRYSTAL, "'": HANGING, "m": MUSHROOM}[c])
                if c != "#" and not outside or c == "#" and at(x, y + 1) not in "#":
                    tile(behind, x, y, BACK if rng.random() < 0.7 else BACK_DARK)
                if c in "oSE":
                    found.append((c, x, y))

        def layer(uid_, name_, kind, **more):
            return {"__identifier": name_, "__type": kind, "__cWid": wide, "__cHei": high, "__gridSize": T, "__opacity": 1, "__pxTotalOffsetX": 0, "__pxTotalOffsetY": 0,
                    "__tilesetDefUid": tilesheet if kind == "Tiles" else None, "__tilesetRelPath": rel if kind == "Tiles" else None, "iid": iid(name, name_), "levelId": uid, "layerDefUid": uid_, "pxOffsetX": 0, "pxOffsetY": 0,
                    "visible": True, "optionalRules": [], "intGridCsv": [], "autoLayerTiles": [], "seed": 1000 + uid_, "overrideTilesetUid": None, "gridTiles": [], "entityInstances": [], **more}
        entities = []
        for i, (c, x, y) in enumerate(found):
            uid_, kind = {"o": (coin, "Coin"), "S": (slime, "Slime"), "E": (way_out, "Exit")}[c]
            px = [x * T + T // 2, y * T + (0 if c == "E" else T // 2)]
            fast = 1.6 + 0.6 * (name == "Shaft")
            entities.append({"__identifier": kind, "__grid": [x, y], "__pivot": [0.5, 0.5], "__tags": [], "__tile": None, "__smartColor": colors[uid_], "iid": iid(name, kind, i), "width": T, "height": T * 2 if c == "E" else T,
                             "defUid": uid_, "px": px, "__worldX": wx + px[0], "__worldY": wy + px[1],
                             "fieldInstances": [{"__identifier": "speed", "__type": "Float", "__value": fast, "__tile": None, "defUid": speed, "realEditorValues": [{"id": "V_Float", "params": [fast]}]}] if c == "S" else []})
        return {"identifier": name, "iid": iid(name), "uid": uid, "worldX": wx, "worldY": wy, "worldDepth": 0, "pxWid": wide * T, "pxHei": high * T, "__bgColor": "#8FCBE6", "bgColor": None, "useAutoIdentifier": False,
                "bgRelPath": None, "bgPos": None, "bgPivotX": 0.5, "bgPivotY": 0.5, "__smartColor": "#ADADB5", "__bgPos": None, "externalRelPath": None, "fieldInstances": [],
                "layerInstances": [layer(things, "Things", "Entities", entityInstances=entities), layer(walls, "Walls", "IntGrid", intGridCsv=values), layer(ground, "Ground", "Tiles", gridTiles=drawn), layer(back, "Back", "Tiles", gridTiles=behind)],
                "__neighbours": [{"levelIid": iid(beside[0]), "dir": beside[1]}]}
    hall_wide = 36
    project = {
        "__header__": {"fileType": "LDtk Project JSON", "app": "LDtk", "doc": "https://ldtk.io/json", "schema": "https://ldtk.io/files/JSON_SCHEMA.json", "appAuthor": "Sebastien 'deepnight' Benard",
                       "appVersion": "1.5.3", "url": "https://ldtk.io"},
        "iid": iid("project"), "jsonVersion": "1.5.3", "appBuildId": 473703, "nextUid": 100, "identifierStyle": "Capitalize", "toc": [], "worldLayout": "Free", "worldGridWidth": 256, "worldGridHeight": 256,
        "defaultLevelWidth": 576, "defaultLevelHeight": 224, "defaultPivotX": 0, "defaultPivotY": 0, "defaultGridSize": T, "defaultEntityWidth": T, "defaultEntityHeight": T, "bgColor": "#40465B",
        "defaultLevelBgColor": "#8FCBE6", "minifyJson": False, "externalLevels": False, "exportTiled": False, "simplifiedExport": False, "imageExportMode": "None", "exportLevelBg": True, "pngFilePattern": None,
        "backupOnSave": False, "backupLimit": 10, "backupRelPath": None, "levelNamePattern": "Level_%idx", "tutorialDesc": None, "customCommands": [], "flags": [],
        "defs": {"layers": layer_defs, "entities": entity_defs, "enums": [], "externalEnums": [], "levelFields": [],
                 "tilesets": [{"__cWid": COLUMNS, "__cHei": ROWS, "identifier": "Tiles", "uid": tilesheet, "relPath": rel, "embedAtlas": None, "pxWid": COLUMNS * T, "pxHei": ROWS * T, "tileGridSize": T, "spacing": 0,
                               "padding": 0, "tags": [], "tagsSourceEnumUid": None, "enumTags": [], "customData": [], "savedSelections": [], "cachedPixelData": None}]},
        "levels": [level(20, "Hall", HALL, 0, 0, ("Shaft", "e")), level(21, "Shaft", SHAFT, hall_wide * T, -6 * T, ("Hall", "w"))],
        "worlds": [], "dummyWorldIid": iid("world"),
    }
    return json.dumps(project, indent=1) + "\n"


PLAYER = """-- Runs and jumps on both maps. They're one world to it: what's solid in a map is solid here.
properties = { speed = 6, jump = 12.5 }

local IDLE, RUN, JUMP = 0, 1, 5
local home, off_ground, asked = nil, 1, 1 -- seconds since it stood, and since Jump was pressed

function on_start(self)
    home = self.position
    game.state.coins = 0
end

local function back_to_start(self)
    self.velocity = vec(0, 0, 0)
    self.position = home
    camera.shake(0.15, 0.2)
end

function on_update(self, dt)
    local move, up = input.axis("horizontal"), self.velocity.y
    local on_ground = self.CharacterController2D.onGround
    off_ground = on_ground and 0 or off_ground + dt
    asked = (input.pressed("space") or input.pressed("w") or input.pressed("up")) and 0 or asked + dt
    if asked < 0.12 and off_ground < 0.1 then -- a little early or late is fine
        up, asked, off_ground = properties.jump, 1, 1
    end
    self.velocity = vec(move * properties.speed, up, 0)

    if move ~= 0 then self.flip_x = move < 0 end
    if not on_ground then self:play(JUMP, 1, 0)
    elseif move ~= 0 then self:play(RUN, 4, 10)
    else self:play(IDLE, 1, 0) end

    if self.position.y < -3 then back_to_start(self) end
end

function on_trigger_enter(self, other)
    if other.tag == "Enemy" then back_to_start(self) end
    if other.tag == "Exit" then -- a rectangle in the LDtk world: its class is its tag
        print("Out of the caves with " .. game.state.coins .. " coins")
        ui.set_text("Message", "You're out, with " .. game.state.coins .. " of " .. game.state.all .. " coins")
        ui.show("Message", true)
    end
end
"""

COIN = """-- What the maps put wherever an object has the class Coin.
function on_start(self)
    game.state.all = (game.state.all or 0) + 1
end

function on_trigger_enter(self, other)
    if other.tag ~= "Player" then return end
    game.state.coins = game.state.coins + 1
    self:destroy()
end
"""

SLIME = """-- Walks up and down. The map says how fast: a property of its object with the same name.
properties = { speed = 1.5 }

local home, way = nil, -1

function on_start(self)
    home = self.position
end

function on_update(self, dt)
    local x = self.position.x + way * properties.speed * dt
    if math.abs(x - home.x) > 2 then way = x > home.x and -1 or 1 end
    self.position = vec(x, home.y, 0)
    self.flip_x = way < 0
end
"""

HUD = """function on_update(self, dt)
    self.UiText.text = "Coins " .. (game.state.coins or 0) .. " / " .. (game.state.all or 0)
end
"""


def sky(x, y):
    top, low = (92, 164, 214), (206, 232, 236)
    k = y / 63
    return tuple(int(a + (b - a) * k) for a, b in zip(top, low)) + (255,)


def main() -> None:
    def sprite(path, frames, order, more=""):
        return f"  SpriteRenderer {{ texture {s.asset(path)} columns {frames} rows 1 order {order} pixelsPerUnit 16 {more} }}"

    def placed(name, path, pos):  # a map in the scene, as any prefab. Its root's id is the same in every map
        return f'entity {s.guid(name)} {{\n  prefab {s.asset(path)}\n  source 269a58ba71dd941f70335a05e1f99bdf\n  Transform {{ position {vec(*pos, 0)} }}\n}}'
    far = WIDE + 36 + 26
    things = [
        s.entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 11 pixelPerfect false }",
                 f"  CameraFollow2D {{ target {s.guid('Player')} offset (0 0.8) smoothing (0.12 0.2) useBounds true boundsMin (0 0) boundsMax ({far} 20) }}", pos=(9.8, 5.5), tag="MainCamera"),
        s.entity("Sky", f"  SpriteRenderer {{ texture {s.asset('Textures/sky.png')} order -100 pixelsPerUnit 64 }}", scale=(640, 12, 1), parent="Camera"),
        placed("Meadow", "Maps/meadow.tmx", (0, HIGH)),
        placed("Caves", "Maps/caves.ldtk", (WIDE, HIGH)),
        s.entity("Player", sprite("Textures/player.png", 6, 20), "  Collider2D { shape Capsule size (0.6 0.95) friction 0 }", "  RigidBody2D { }", "  CharacterController2D { }", s.script("player"), pos=(3, 3.6), tag="Player"),
        s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }"),
        s.entity("Coins", rect((104, 32), (170, 40), (0, 0)), words("Coins", 26, "Left"), s.script("hud"), parent="Interface"),
        s.entity("Hint", rect((0, 32), (900, 40), (0.5, 0)), words("A and D or the arrows: run     Space: jump", 18), parent="Interface"),
        s.entity("Message", rect((0, 150), (900, 60), (0.5, 0)), words("", 34, color=(1, 1, 1, 1)), parent="Interface", active=False),
    ]
    s.scene(*things)

    def prefab(name, *components, tag):
        s.file(f"Prefabs/{name}.prefab", f'# Ayana scene (docs/DECISIONS.md D-034)\nayana-scene 2\nname "{name}"\n\n' + s.entity(name, *components, tag=tag) + "\n")
    prefab("Coin", sprite("Textures/coin.png", 4, 15, "frameCount 4 fps 8"), "  Collider2D { shape Circle radius 0.35 sensor true }", s.script("coin"), tag="Coin")
    prefab("Slime", sprite("Textures/slime.png", 2, 15, "frameCount 2 fps 3"), "  RigidBody2D { type Kinematic }", "  Collider2D { shape Circle radius 0.35 offset (0 -0.1) sensor true }", s.script("slime", speed=1.5), tag="Enemy")
    for name, text in (("player", PLAYER), ("coin", COIN), ("slime", SLIME), ("hud", HUD)):
        s.file(f"Scripts/{name}.lua", text)
    s.file("Maps/meadow.tmx", meadow())
    s.file("Maps/tiles.tsx", tileset())
    s.file("Maps/caves.ldtk", caves())
    s.file("Maps/tiles.png", tiles())
    s.file("Textures/sky.png", png(4, 64, sky))
    for name in ("player", "coin", "slime"):  # the platformer's
        with open(f"{ROOT}/samples/Sandbox/Assets/Textures/{name}.png", "rb") as fh:
            s.file(f"Textures/{name}.png", fh.read())
    s.font()
    s.project()


if __name__ == "__main__":
    main()
