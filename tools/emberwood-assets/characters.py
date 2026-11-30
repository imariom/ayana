"""The hero (hand-placed pixels) and the spectral wolves. CC0."""

from __future__ import annotations

import math
from PIL import Image, ImageDraw

from palette import c, canvas, new, outline, put, rim, sheet, stamp

HERO_LEGEND = {
    "H": "cloak4", "h": "cloak3", "d": "cloak2", "D": "cloak1", "b": "wood1", "B": "wood3",
    "l": "skin4", "s": "skin3", "S": "skin2", "e": "ink", "p": "red4", "r": "red3", "R": "red1",
    "w": "wood3", "g": "gold", "n": "wood1", "N": "wood3",
}

HERO_DOWN = [
    "......hhhhhh......",
    "....hhHHHHHHhh....",
    "...hHHHHhhhhhhd...",
    "..hHHhhhhhhhhhhd..",
    "..hHhhbbbbbbhhhd..",
    "..hhhbbBBbbbbhhd..",
    "..hhbbslsssbbbhd..",
    "..hhsllsssssssdd..",
    "..hhslesssseSsdd..",
    "..dhssesssseSSdD..",
    "...dSssssSSsSSd...",
    "....rrrrrrrrrr....",
    "...rppppprrrrRR...",
    "..dRRrrrrrrRRRRd..",
    "..hhhRRRRRRRRhdd..",
    ".shHHhhhdhhhhhddS.",
    ".shHhhhhdhhhhhddS.",
    ".DhhhwwwggwwwhddD.",
    "...hHhhhdhhhhdd...",
    "..hHHhhhdhhhhhdd..",
    "..hHhhhhdhhhhhdD..",
    "..DddddDDDddddDD..",
]

HERO_UP = [
    "......hhhhhh......",
    "....hhHHHHHHhh....",
    "...hHHHHHHhhhhd...",
    "..hHHHhhhhhhhhhd..",
    "..hHHhhhhhhhhhhd..",
    "..hHhhhhhdhhhhdd..",
    "..hhhhhhhdhhhhdd..",
    "..hhhhhhhdhhhddd..",
    "..dhhhhhhdhhhddD..",
    "..dhhhhhhhhhdddD..",
    "...ddhhhhhhhddD...",
    "....rrrrrrrrrr....",
    "...rpprrrrrrrRR...",
    "..dRRRRRrprRRRRd..",
    "..hhhhhhrprhhhdd..",
    ".shHHhhhrprhhhddS.",
    ".shHhhhhrrRhhhddS.",
    ".DhHhhhhRrRhhhddD.",
    "...hHhhhhRRhhdd...",
    "..hHHhhhhhhhhhdd..",
    "..hHhhhhhhhhhhdD..",
    "..DddddDDDddddDD..",
]

HERO_SIDE = [
    "......hhhhhh......",
    "....hhHHHHHHhh....",
    "...hHHHHHHhhhhhh..",
    "..hHHhhhhhhhhhhhd.",
    "..hHhhhhhhbbbbbh..",
    "..hhhhhhhbbBBbbb..",
    "..hhhhhhbbslsssb..",
    "..hhhhhhbsllssss..",
    "..dhhhhhdssssses..",
    "..ddhhhhdSsssseSs.",
    "...dddhhddSsssSS..",
    ".....rrrrrrrrr....",
    "...rrpppprrrrR....",
    ".rrrRRrrrrrRRd....",
    "rrRRdhhhhhRRhd....",
    "....hHHhhhhhdd....",
    "....hHhhhsshdd....",
    "....hwwwwsSgwd....",
    "....hHhhhhhhdd....",
    "...hHHhhhhhhhdd...",
    "...hHhhhhhhhhdD...",
    "...DddddDDdddDD...",
]

LEGS = {  # front / back: standing, left foot up, right foot up
    "front": [["....NNn....NNn....", "....NNn....NNn....", "....nnn....nnn...."],
              ["....nnn....NNn....", "...........NNn....", "...........nnn...."],
              ["....NNn....nnn....", "....NNn...........", "....nnn..........."]],
    "side": [["......NNn.NNn.....", "......NNn.NNn.....", "......nnnn.nnnn..."],
             [".....NNn...NNn....", "....NNn.....NNn...", "....nnnn....nnnn.."],
             [".......NNnNn......", ".......NNnNn......", ".......nnnnnnn...."]],
}

HERO_W, HERO_H = 32, 32
DOWN, UP, SIDE = 0, 1, 2


def blade(d: ImageDraw.ImageDraw, hand, tip) -> None:
    """The sword: a bright blade with a darker back edge, a gold guard at the hand."""
    dx, dy = tip[0] - hand[0], tip[1] - hand[1]
    length = max(1.0, math.hypot(dx, dy))
    nx, ny = round(-dy / length), round(dx / length)
    d.line([(hand[0] + nx, hand[1] + ny), (tip[0] + nx // 2, tip[1] + ny // 2)], fill=c("stone4"))
    d.line([hand, tip], fill=c("white"))
    gx, gy = round(hand[0] + dx / length * 2), round(hand[1] + dy / length * 2)
    d.line([(gx - nx * 2, gy - ny * 2), (gx + nx * 2, gy + ny * 2)], fill=c("gold"))


def hero_frame(facing: int, pose: str, n: int) -> Image.Image:
    img, d = canvas(HERO_W, HERO_H)
    body = [HERO_DOWN, HERO_UP, HERO_SIDE][facing]
    legs = LEGS["side" if facing == SIDE else "front"]
    leg = [1, 0, 2, 0][n % 4] if pose == "walk" else 0
    bob = 1 if pose == "walk" and n % 2 else 0
    lean = 1 if pose == "attack" and n == 1 and facing == SIDE else 0
    ox, oy = 7 + lean, 2 + bob
    # The sword goes behind the body when facing away or when raised.
    if pose == "attack":
        if facing == DOWN:
            hand, tip = ((24, 19), (30, 12)) if n == 0 else ((22, 22), (23, 31))
        elif facing == UP:
            hand, tip = ((9, 17), (2, 10)) if n == 0 else ((21, 12), (22, 1))
        else:
            hand, tip = ((17, 17), (10, 6)) if n == 0 else ((22, 19), (31, 18))
        if facing == UP or (facing == SIDE and n == 0):
            blade(d, hand, tip)
    elif facing == UP:
        blade(d, (8, 19 + bob), (5, 28 + bob))
    stamp(img, legs[leg], 7, 24, HERO_LEGEND)
    stamp(img, body, ox, oy, HERO_LEGEND)
    # The scarf's tail lifts while moving.
    if facing == SIDE:
        flutter = n % 2 if pose == "walk" else 0
        for i, (x, y) in enumerate(((6, 15), (5, 15), (4, 16), (3, 16), (2, 17))):
            put(img, x + lean, y + bob - (flutter if i > 1 else 0), "red3" if i < 3 else "red1")
    if pose == "attack":
        if not (facing == UP or (facing == SIDE and n == 0)):
            blade(d, hand, tip)
        d.rectangle([hand[0] - 1, hand[1] - 1, hand[0], hand[1]], fill=c("skin3"))
    elif facing == DOWN:
        blade(d, (23, 20 + bob), (26, 28 + bob))
    elif facing == SIDE:
        blade(d, (18, 20 + bob), (25, 25 + bob))
    return outline(img)


def hero_sheet() -> Image.Image:
    """7 columns x 3 rows (down, up, side): idle, walk x4, attack x2."""
    frames = []
    for facing in (DOWN, UP, SIDE):
        frames.append(hero_frame(facing, "idle", 0))
        frames += [hero_frame(facing, "walk", i) for i in range(4)]
        frames += [hero_frame(facing, "attack", i) for i in range(2)]
    return sheet(frames, 7)


WOLF_W, WOLF_H = 48, 32


def spirit_tongue(img: Image.Image, x: int, y: int, height: int, lean: float) -> None:
    """A lick of spirit fire rising from (x, y) and trailing backwards."""
    for i in range(height):
        u = i / max(1, height - 1)
        tx = round(x - lean * u * u)
        wide = 2 if u < 0.35 else 1 if u < 0.7 else 0
        for dx in range(-wide, 1):
            shade = 5 if u < 0.2 and dx == 0 else 4 if u < 0.45 else 3 if u < 0.75 else 2
            put(img, tx + dx, y - i, "spirit%d" % shade)


def leg(d: ImageDraw.ImageDraw, hip, knee, paw, color: str) -> None:
    d.line([hip, knee], fill=c(color), width=3)
    d.line([knee, paw], fill=c(color), width=2)
    d.rectangle([paw[0] - 1, paw[1] - 1, paw[0] + 2, paw[1]], fill=c(color))


def wolf_frame(pose: str, n: int) -> Image.Image:
    """Facing right; the game flips it. Feet on row 24."""
    img, d = canvas(WOLF_W, WOLF_H)
    crouch = 2 if pose == "idle" else 0
    lunge = pose == "lunge"
    bob = 1 if pose == "walk" and n % 2 else 0
    y = bob + crouch - (2 if lunge else 0)
    stride = [(-3, 3), (-1, 1), (3, -3), (1, -1)][n % 4] if pose == "walk" else (0, 0)
    # Far legs first (darker), then the body over them, then the near legs.
    far = [((17, 18 + y), (16, 21), (16 + stride[1], 24)), ((31, 18 + y), (32, 21), (32 + stride[0], 24))]
    near = [((14, 17 + y), (11, 20), (12 + stride[0], 24)), ((29, 17 + y), (30, 21), (29 + stride[1], 24))]
    if lunge:
        far = [((17, 17 + y), (11, 20), (7, 22)), ((31, 16 + y), (37, 18), (42, 19))]
        near = [((14, 16 + y), (8, 18), (3, 21)), ((29, 17 + y), (35, 21), (40, 23))]
    for hip, knee, paw in far:
        leg(d, hip, knee, paw, "fur1")
    wag = [0, 1, 2, 1][n % 4]
    tail = [(14, 12 + y), (8, 9 + y - wag), (3, 10 + y - wag), (6, 13 + y), (10, 13 + y), (14, 17 + y)]
    d.polygon(tail, fill=c("fur2"))
    d.ellipse([11, 11 + y, 24, 20 + y], fill=c("fur2"))                                          # haunches
    d.polygon([(18, 12 + y), (28, 9 + y), (34, 11 + y), (33, 19 + y), (24, 18 + y), (18, 19 + y)], fill=c("fur2"))
    d.ellipse([24, 9 + y, 35, 20 + y], fill=c("fur3"))                                           # shoulders
    hx, hy = (35, 10 + y) if not lunge else (37, 11 + y)
    if pose == "idle":
        hy += 2
    d.polygon([(30, 11 + y), (hx, hy - 2), (hx + 3, hy + 5), (31, 18 + y)], fill=c("fur3"))      # neck
    d.polygon([(hx - 1, hy - 2), (hx + 5, hy - 2), (hx + 8, hy + 1), (hx + 11, hy + 2), (hx + 10, hy + 4),
               (hx + 4, hy + 5), (hx - 1, hy + 4)], fill=c("fur3"))                              # head
    d.polygon([(hx, hy - 2), (hx + 1, hy - 7), (hx + 4, hy - 2)], fill=c("fur2"))                # ears
    d.polygon([(hx + 3, hy - 2), (hx + 5, hy - 6), (hx + 6, hy - 1)], fill=c("fur3"))
    img = rim(img, light=(16, 36, 62))
    d = ImageDraw.Draw(img)
    for hip, knee, paw in near:
        leg(d, hip, knee, paw, "fur3")
        put(img, paw[0] + 2, paw[1], "spirit3")
    # chest fur and belly shade
    for x, yy in ((30, 17), (31, 18), (28, 18), (32, 16), (20, 17), (15, 17)):
        put(img, x, yy + y, "fur4")
    # eyes, nose, jaws
    put(img, hx + 4, hy, "spirit5")
    put(img, hx + 5, hy, "spirit4")
    put(img, hx + 11, hy + 2, "ink")
    if lunge:
        d.polygon([(hx + 3, hy + 6), (hx + 10, hy + 7), (hx + 4, hy + 8)], fill=c("fur2"))
        for x in (hx + 5, hx + 7, hx + 9):
            put(img, x, hy + 5, "white")
        put(img, hx + 8, hy + 6, "red2")
    else:
        d.line([(hx + 5, hy + 4), (hx + 9, hy + 4)], fill=c("fur1"))
        put(img, hx + 8, hy + 5, "white")
    img = outline(img, 0.28)
    # The spectral mane and tail fire, outside the outline so they glow.
    phase = n * 2
    for i, (x, yy, h) in enumerate(((32, 10, 6), (28, 9, 8), (24, 10, 6), (20, 11, 5), (15, 12, 4))):
        spirit_tongue(img, x, yy + y, h + (phase + i * 3) % 4, 3.0 + (i % 2) * 1.5 + (2.0 if lunge else 0))
    spirit_tongue(img, 5, 10 + y - wag, 7 + (phase % 3), 4.0)
    spirit_tongue(img, 8, 10 + y - wag, 4 + ((phase + 1) % 3), 3.0)
    spirit_tongue(img, hx + 1, hy - 5, 3 + phase % 2, 2.0)
    return img


def wolf_sheet() -> Image.Image:
    """6 columns: walk x4, lunge, idle (the crouch)."""
    return sheet([wolf_frame("walk", i) for i in range(4)] + [wolf_frame("lunge", 0), wolf_frame("idle", 1)], 6)


def shadow(w: int, h: int) -> Image.Image:
    """A soft contact shadow for something that moves."""
    img = new(w, h)
    for y in range(h):
        for x in range(w):
            dist = ((x + 0.5 - w / 2) / (w / 2)) ** 2 + ((y + 0.5 - h / 2) / (h / 2)) ** 2
            if dist < 1.0:
                img.putpixel((x, y), (8, 6, 24, 130 if dist < 0.45 else 80))
    return img
