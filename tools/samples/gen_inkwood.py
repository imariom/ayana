#!/usr/bin/env python3
"""Writes the Inkwood sample (TODO 6.5 and 6.6, D-378, D-379): a wood at dusk drawn from curves and shapes, with no picture but its grass, and a wanderer
on bones, whose feet find the ground by themselves and whose hand reaches for fireflies.

    python tools/samples/gen_inkwood.py

Writes samples/Inkwood/. Run it again after changing something here; the output is the same every time.
"""

import json
import math
import random

from kit import Sample, png, rect, vec, words

s = Sample("Inkwood")
INK = (0.07, 0.065, 0.12)
START, RAVINE, OVER, END = -14, 41, 48, 86  # the ground's parts, from left to right


def height(x: float) -> float:
    """The ground, in units."""
    return 0.9 * math.sin(x * 0.21) + 0.45 * math.sin(x * 0.47 + 1.3) + (1.4 * math.sin((x - 48) * 0.16) if x > 48 else 0)


# --- The wanderer: an atlas of its parts, and a skeleton as Spine writes it ---

HIP, THIGH, SHIN, ANKLE, TORSO, ARM = 75, 37, 37, 8, 50, 30
PLACES = {"body": (2, 2, 60, 76), "head": (64, 2, 58, 52), "thigh": (2, 82, 52, 18), "shin": (2, 102, 50, 16), "foot": (58, 82, 32, 16), "upper": (58, 102, 42, 14), "fore": (58, 58, 42, 14),
          "lantern": (128, 2, 30, 44), "scarf": (128, 50, 34, 16)}
SHEET = (168, 122)


def parts() -> bytes:
    """Each pixel is looked at in nine places, for soft edges."""
    ink, edge, red, dark_red = (30, 28, 48), (66, 62, 98), (224, 84, 74), (176, 54, 62)

    def capsule(x, y, ax, ay, bx, by, r):
        t = max(0, min(1, ((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / max(1e-6, (bx - ax) ** 2 + (by - ay) ** 2)))
        return math.hypot(x - ax - (bx - ax) * t, y - ay - (by - ay) * t) < r

    def limb(w, h):
        return lambda x, y: (edge if y < h / 2 - 3 else ink) if capsule(x, y, h / 2, h / 2, w - h / 2, h / 2, h / 2 - 1) else None

    def body(x, y):  # a cloak, wider below
        half = 11 + y * 0.2 + (2 * math.sin(x * 0.55) if y > 68 else 0)
        if not 3 < y < 72 + 2 * math.sin(x * 0.7) or abs(x - 30) > half:
            return None
        return edge if x - 30 > half - 3 else ink

    def head(x, y):  # a hood with a point behind, and two eyes in it
        if math.hypot((x - 32) / 1.02, y - 28) < 20 or capsule(x, y, 24, 18, 6, 10, 7 - (24 - max(6, min(24, x))) * 0.25):
            if math.hypot((x - 39) / 0.8, (y - 30) / 1.05) < 12.5:
                return (250, 246, 226) if math.hypot((x - 36) / 0.8, y - 30) < 2.9 or math.hypot((x - 44) / 0.8, y - 30) < 2.9 else (14, 13, 26)
            return edge if y < 15 and x > 20 else ink
        return None

    def foot(x, y):
        return ink if capsule(x, y, 8, 9, 23, 10, 5.5) and y < 14 else None

    def lantern(x, y):
        if capsule(x, y, 15, 2, 15, 10, 1.4) or 10 <= y < 14 and abs(x - 15) < 9 or 38 <= y < 42 and abs(x - 15) < 10:
            return ink
        if 14 <= y < 38 and abs(x - 15) < 10:
            return ink if abs(x - 15) > 8 or abs(x - 15) < 0.9 else (255, 226, 130) if y > 20 else (250, 190, 96)
        return None

    def scarf(x, y):
        return (red if y < 9 else dark_red) if capsule(x, y, 7, 8, 27, 8, 6.5) else None
    draw = {"body": body, "head": head, "thigh": limb(52, 18), "shin": limb(50, 16), "foot": foot, "upper": limb(42, 14), "fore": limb(42, 14), "lantern": lantern, "scarf": scarf}

    def pixel(px, py):
        for name, (x0, y0, w, h) in PLACES.items():
            if x0 <= px < x0 + w and y0 <= py < y0 + h:
                got = [c for i in range(3) for j in range(3) if (c := draw[name](px - x0 + (i + 0.5) / 3, py - y0 + (j + 0.5) / 3))]
                if got:
                    return tuple(round(sum(c[k] for c in got) / len(got)) for k in range(3)) + (round(255 * len(got) / 9),)
        return (0, 0, 0, 0)
    return png(*SHEET, pixel)


def skeleton() -> str:
    bones = [dict(name="root"), dict(name="hips", parent="root", y=HIP), dict(name="torso", parent="hips", length=TORSO, rotation=90), dict(name="head", parent="torso", length=34, x=TORSO + 4)]
    for i in range(4):  # the scarf hangs back from the neck
        bones.append(dict(name=f"scarf-{i + 1}", parent=f"scarf-{i}" if i else "torso", length=20, x=20 if i else TORSO, **({} if i else {"y": 6, "rotation": 100})))
    for side, x in (("back", 5), ("front", -5)):
        bones += [dict(name=f"upper-{side}", parent="torso", length=ARM, x=TORSO - 8, y=x, rotation=-172 if side == "front" else 172), dict(name=f"fore-{side}", parent=f"upper-{side}", length=ARM, x=ARM, rotation=16 if side == "front" else -4),
                  dict(name=f"thigh-{side}", parent="hips", length=THIGH, x=x, rotation=-90), dict(name=f"shin-{side}", parent=f"thigh-{side}", length=SHIN, x=THIGH), dict(name=f"foot-{side}", parent=f"shin-{side}", length=20, x=SHIN, rotation=90)]
    bones.append(dict(name="lantern", parent="fore-front", x=ARM + 2))
    slots, shapes = [], {}

    def slot(name, part, x, y=0.0, turned=0, color=""):
        w, h = PLACES[part][2:]
        slots.append({"name": name, "bone": name, "attachment": part, **({"color": color} if color else {})})
        shapes[name] = {part: {"x": x, "y": y, "width": w, "height": h, **({"rotation": turned} if turned else {})}}
    far = "b8b8d0ff"
    slot("upper-back", "upper", 14, color=far), slot("fore-back", "fore", 14, color=far)
    slot("foot-back", "foot", 5, 1, color=far), slot("shin-back", "shin", 18, color=far), slot("thigh-back", "thigh", 18, color=far)
    for i in range(4, 0, -1):
        slot(f"scarf-{i}", "scarf", 10)
    slot("foot-front", "foot", 5, 1), slot("shin-front", "shin", 18), slot("thigh-front", "thigh", 18)
    slot("torso", "body", 22, 0, -90), slot("head", "head", 14, 2, -90)
    slot("lantern", "lantern", 0), slot("upper-front", "upper", 14), slot("fore-front", "fore", 14)

    def sway(far_, seconds=2.4):
        return {"rotate": [{"time": 0, "value": 0}, {"time": seconds / 2, "value": far_}, {"time": seconds, "value": 0}]}
    return json.dumps({"skeleton": {"hash": " ", "spine": "4.1.24", "x": -40, "y": 0, "width": 80, "height": 175}, "bones": bones, "slots": slots,
                       "skins": [{"name": "default", "attachments": shapes}], "animations": {"idle": {"bones": {"torso": sway(-1.5), "head": sway(3), "upper-back": sway(6), "fore-back": sway(5)}}}}, indent=1) + "\n"


def atlas() -> str:
    return f"wanderer.png\nsize: {SHEET[0]},{SHEET[1]}\nfilter: Linear,Linear\n" + "".join(f"{name}\nbounds: {x},{y},{w},{h}\n" for name, (x, y, w, h) in PLACES.items())


WANDERER = f"""-- The wanderer: walks, jumps, and puts each foot where the ground is (Inkwood, D-378). No walk is drawn anywhere: a foot stays where it was put until the
-- body has gone past it, and then swings to its next place. The knees follow by inverse kinematics, and so does the arm with the lantern.
properties = {{ speed = 3.2, jump = 8.5 }}

local STRIDE = 1.15 -- how far the body goes while both feet take a step
local ANKLE = {ANKLE / 100} -- the end of the shin is this much above the sole
local TALL = 0.75 -- from the body's middle to the ground

local figure, light
local was, still, walks = nil, 1, false -- where it was, for how long it hasn't got anywhere, and so whether it walks
local way, gone, sunk = 1, 0, 0 -- where it looks, how far it has walked, and how much lower the hips are
local feet = {{ {{ bone = "shin-front", after = 0, side = 0.13 }}, {{ bone = "shin-back", after = 0.5, side = -0.13 }} }}
local hand = vec(0.4, 0, 0) -- where the lantern's hand is, from the body's middle

local function ground(self, x)
    local from = vec(x, self.position.y + 0.5, 0)
    local hit = physics.raycast(from, from - vec(0, 2.2, 0), self)
    return hit and hit.point.y < self.position.y - TALL + 0.5 and hit.point.y or nil -- what's higher is a wall
end

function on_start(self)
    game.state.found = 0
    figure = scene.find("Figure")
    light = scene.find("Lantern Light")
    for _, foot in feet do foot.at = self.position + vec(foot.side, -TALL, 0) end
end

-- Where a foot is now: standing, on its way to its next place, or hanging in the air.
local function step(self, foot, moving, on_ground, dt)
    local part = (gone / STRIDE + foot.after) % 1
    if not on_ground then
        local hang = self.position + vec(foot.side * 1.6 * way, -TALL + 0.16 + (foot.after > 0 and 0.12 or 0), 0)
        foot.at = foot.at + (hang - foot.at) * math.min(1, dt * 14)
        foot.from = nil
        return
    end
    if not moving then
        local x = self.position.x + foot.side
        local y = ground(self, x) or self.position.y - TALL
        foot.at = foot.at + (vec(x, y, 0) - foot.at) * math.min(1, dt * 10)
        foot.from = nil
    elseif part < 0.5 then -- it stands
        if foot.from then
            foot.at = vec(foot.at.x, ground(self, foot.at.x) or foot.at.y, 0)
            foot.from = nil
        end
        local behind = (self.position.x - foot.at.x) * way
        if behind > STRIDE * 0.6 or behind < -STRIDE * 0.6 then foot.at = vec(self.position.x, ground(self, self.position.x) or foot.at.y, 0) end
    else -- it swings, over what's in its way
        foot.from = foot.from or foot.at
        local t = (part - 0.5) * 2
        local x = self.position.x + way * STRIDE * (0.25 + (1 - t) * 0.5)
        local y = ground(self, x) or self.position.y - TALL
        local smooth = t * t * (3 - 2 * t)
        foot.at = foot.from + (vec(x, y, 0) - foot.from) * smooth + vec(0, 0.24 * math.sin(math.pi * t), 0)
    end
end

function on_update(self, dt)
    local move, body = input.axis("horizontal"), self.CharacterController2D
    local up = self.velocity.y
    if body.onGround and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then up = properties.jump end
    self.velocity = vec(move * properties.speed, up, 0)
    if move ~= 0 then
        local to = move > 0 and 1 or -1
        if to ~= way then
            way = to
            figure.flip_x = way < 0
        end
    end
    if self.position.y < -7 then -- into the ravine
        self.velocity = vec(0, 0, 0)
        self.position = vec({RAVINE - 4}, 3, 0)
    end
end

-- After everything has moved, as the bones reach for places in the world.
function on_late_update(self, dt)
    local on_ground, far = self.CharacterController2D.onGround, math.abs(self.position.x - (was or self.position.x))
    was = self.position.x
    still = far > 0.002 and 0 or still + dt -- a fast screen has frames in which nothing moves
    walks = input.axis("horizontal") ~= 0 and still < 0.1
    if walks and on_ground and far < 1 then gone += far end
    local lowest = 0
    for _, foot in feet do
        step(self, foot, walks, on_ground, dt)
        if on_ground then lowest = math.min(lowest, foot.at.y - (self.position.y - TALL)) end
    end
    -- On a slope the hips go down until the lower foot can stand.
    sunk = sunk + (math.clamp(lowest, -0.3, 0) - sunk) * math.min(1, dt * 10)
    figure.local_position = vec(0, -TALL + sunk + (walks and on_ground and 0.03 * math.cos(gone / STRIDE * math.pi * 4) or 0), 0)
    local knee = self.position + vec(way * 3, -0.2, 0)
    for _, foot in feet do figure:reach_for(foot.bone, foot.at + vec(0, ANKLE, 0), 1, knee) end

    -- The lantern goes to the nearest firefly in reach, or hangs before the wanderer.
    local rest = self.position + vec(way * 0.42, 0.12 + 0.03 * math.sin(gone * 5), 0)
    local to, nearest, eyes = rest, 1.9, nil
    for _, fly in scene.find_all("Firefly") do
        local far = vector.magnitude(fly.position - self.position)
        if far < nearest then to, nearest = fly.position, far end
        if far < 5 and not eyes then eyes = fly.position end
    end
    hand = hand + (to - self.position - hand) * math.min(1, dt * 7)
    figure:reach_for("fore-front", self.position + hand, 1, self.position + vec(-way * 0.5, -1.5, 0))
    figure:look_toward("head", eyes or self.position + vec(way * 4, 0.6, 0), 0.8, 30)
    local tip = figure:joint_position("lantern") or self.position + hand
    local elbow = figure:joint_position("fore-front")
    if elbow then -- it hangs straight down, however the arm is
        figure:turn_bone("lantern", -math.deg(math.atan2(tip.y - elbow.y, (tip.x - elbow.x) * way)))
    end
    light.position = tip - vec(0, 0.06, 0)
    game.state.lantern = tip

    -- The scarf blows back, the more the faster it goes.
    local wind, t = math.abs(self.velocity.x) / properties.speed, game.time()
    for i = 1, 4 do
        figure:turn_bone("scarf-" .. i, (i == 1 and 48 or 8) * (1 - wind) + (6 + 10 * wind) * math.sin(t * (3 + 5 * wind) - i * 0.9))
    end
end
"""

FIREFLY = """-- Hovers around its place until the lantern touches it, and then goes with the wanderer.
local home, t, caught = nil, 0, nil

function on_start(self)
    home, t = self.position, self.position.x * 1.7
end

function on_update(self, dt)
    t = t + dt
    if caught then
        local turn = t * 1.4 + caught * math.pi * 2 / 7
        local to = scene.find("Wanderer").position + vec(math.cos(turn) * 0.95, 0.75 + math.sin(turn) * 0.32, 0)
        self.position = self.position + (to - self.position) * math.min(1, dt * 4)
        return
    end
    self.position = home + vec(math.sin(t * 0.9) * 0.35, math.sin(t * 1.7) * 0.22, 0)
    local tip = game.state.lantern
    if tip and vector.magnitude(tip - self.position) < 0.5 then
        caught = game.state.found -- its place in the ring around the wanderer
        game.state.found = caught + 1
        self.tag = "Caught"
        ui.set_text("Count", "Fireflies " .. caught + 1 .. " / " .. caught + 1 + #scene.find_all("Firefly"))
        if #scene.find_all("Firefly") == 0 then
            ui.show("Done", true)
            print("All the fireflies are found")
        end
    end
end
"""

RAFT = """-- A log that goes along a curve and back (D-379), and carries who stands on it.
local track
local along, speed = 0, 1.6

function on_start(self)
    track = scene.find("Track")
end

function on_fixed_update(self, dt)
    along += speed * dt
    if along < 0 or along > track:path_length() then speed = -speed end
    self.position = track:path_position(math.clamp(along, 0, track:path_length()))
end
"""


def grass(x, y):
    """Blades of ink, the same at both ends."""
    up = 40 - y
    if up <= 0:
        return (18, 17, 31, 255)
    rng = random.Random(6)
    for i in range(36):
        at, tall, lean = i * 128 / 36 + rng.uniform(-2, 2), rng.uniform(9, 36) * (0.55 if i % 3 else 1), rng.uniform(-9, 9)
        t = up / tall
        for over in (-128, 0, 128):
            if t < 1 and abs(x + 0.5 - at - over - lean * t * t) < 2.7 * (1 - t) + 0.4:
                return (18, 17, 31, 255)
    return (18, 17, 31, 0)


def sky(x, y):
    stops = ((0, (38, 36, 84)), (0.42, (108, 74, 128)), (0.68, (226, 124, 116)), (0.84, (250, 186, 132)), (1, (252, 214, 158)))
    k = y / 255
    for (a, low), (b, high) in zip(stops, stops[1:]):
        if k <= b:
            t = (k - a) / (b - a)
            return tuple(round(p + (q - p) * t) for p, q in zip(low, high)) + (255,)
    return stops[-1][1] + (255,)


def main() -> None:
    def shape(kind, color, order, more="", size=(1, 1)):
        color = tuple(color) + (1,) * (4 - len(color))
        return f"  Shape2D {{ kind {kind} size {vec(*size)} color {vec(*color)} order {order} {more} }}"

    def path(points, smooth=True):  # each: where, whether it's in a curve, and how wide the outline is there
        return "points [ " + " ".join(f"{{ at {vec(x, y)} joint {'Smooth' if soft and smooth else 'Corner'}{f' width {wide[0]:g}' if wide else ''} }}" for x, y, soft, *wide in points) + " ]"

    def fade(color, angle=-90):
        return f"gradient Linear gradientColor {vec(*color, 1)} gradientAngle {angle}"

    def tree(name, x, tall, lean, order, color=INK, scale=1.0):
        """A bare tree: each bough a line that gets thinner to its tip."""
        foot, boughs = height(x) - 0.25, []
        def at(t):
            return (lean * t * t, tall * t)
        boughs.append([(-0.05, 0, True, 1.9), (*at(0.12), True, 1.0), (*at(0.5), True, 0.7), (*at(0.8), True, 0.36), (*at(1), True, 0)])
        for i, t in enumerate((0.42, 0.55, 0.66, 0.77, 0.87)):
            side, far = (1 if i % 2 else -1), tall * (0.62 - t * 0.45)
            (bx, by), w = at(t), 0.62 - t * 0.5
            boughs.append([(bx, by, True, w), (bx + side * far * 0.45, by + far * 0.28, True, w * 0.62), (bx + side * far * 0.8, by + far * 0.72, True, w * 0.3), (bx + side * far * 0.86, by + far * 1.05, True, 0)])
            boughs.append([(bx + side * far * 0.45, by + far * 0.28, True, w * 0.5), (bx + side * far * 0.85, by + far * 0.3, True, w * 0.26), (bx + side * far * 1.15, by + far * 0.48, True, 0)])
        return [s.entity(f"{name}{f' Bough {i}' if i else ''}", shape("Path", color, order, path(b) + f" closed false filled false outline 0.5 outlineColor {vec(*color, 1)}"),
                         pos=(0, 0) if i else (x, foot), scale=(1, 1, 1) if i else (scale, scale, 1), parent=name if i else "") for i, b in enumerate(boughs)]

    def ground(name, left, right):
        def rock(x, way):  # a wall where the wood ends
            y = height(x)
            return [(x - way * 0.2, y + 14, False), (x - way * 1.1, y + 9, False), (x - way * 0.7, y + 6.2, False), (x - way * 1.7, y + 3.4, False), (x - way * 1.5, y + 1.6, False), (x - way * 2.1, height(x - way * 2.1), False)]
        points = [(left, -9, False), (right, -9, False)] + (rock(right, 1) if right == END else [(right, height(right), False)])
        x = right - (3.2 if right == END else 1.6)
        while x > left + (2.8 if left == START else 1):
            points.append((x, height(x), True))
            x -= 1.6
        points += rock(left, -1)[::-1] if left == START else [(left, height(left), False)]
        return s.entity(name, shape("Path", INK, 0, path(points) + f" edges [ {{ texture {s.asset('Textures/grass.png')} height 0.55 offset 0.02 from 35 to 145 }} ]"), "  Collider2D { shape Outline }")

    def ridge(name, color, order, scroll, seed, base, wave, tall):
        """Hills with pines on them, as one shape."""
        rng, top, x = random.Random(seed), [], -34.0
        while x < 70:
            y = base + wave * math.sin(x * 0.19 + seed) + wave * 0.5 * math.sin(x * 0.43 + seed * 2)
            if rng.random() < 0.7:
                high, half = tall * rng.uniform(0.6, 1.25), tall * rng.uniform(0.15, 0.2)
                left, right = [], []
                for i in range(4):  # four tiers of branches
                    up, wide = high * (0.12 + i * 0.22), half * (1.12 - i * 0.24)
                    left += [(x + half * 1.2 - wide, y + up, False), (x + half * 1.2 - wide * 0.42, y + up + high * 0.16, False)]
                    right += [(x + half * 1.2 + wide, y + up, False), (x + half * 1.2 + wide * 0.42, y + up + high * 0.16, False)]
                top += [(x + half * 1.05, y - 0.1, False), (x + half * 1.05, y + high * 0.12, False)] + left + [(x + half * 1.2, y + high, False)] + right[::-1] + [(x + half * 1.35, y + high * 0.12, False), (x + half * 1.35, y - 0.1, False)]
                x += half * 2.4 + rng.uniform(0, 0.8) * tall * 0.4
            else:
                top.append((x, y, False))
                x += rng.uniform(0.6, 1.6)
        points = [(x, -14, False), (-34, -14, False)] + top
        return s.entity(name, shape("Path", color, order, path(points) + " " + fade([c + (m - c) * 0.6 for c, m in zip(color, (0.78, 0.42, 0.52))])), f"  Parallax2D {{ scroll {vec(scroll, 0.9)} }}")

    def gate(x):
        """A wall of an old house, with a doorway and two windows: shapes cut out of it."""
        foot = height(x)
        wall = [(-2.1, -1.2, False), (2.3, -1.2, False), (2.1, 2.5, False), (1.75, 2.62, False), (1.6, 3.3, False), (1.05, 3.4, False), (0.85, 4.0, False), (0.1, 4.25, False), (-0.2, 3.9, False), (-0.9, 3.95, False), (-1.1, 3.1, False), (-1.95, 2.95, False)]
        door = [(-0.85, -1.5, False), (0.85, -1.5, False), (0.85, 1.55, False), (0.6, 2.13, True), (0, 2.4, True), (-0.6, 2.13, True), (-0.85, 1.55, False)]
        return [
            s.entity("Old Wall", shape("Path", INK, -2, path(wall)), pos=(x, foot)),
            s.entity("Doorway", shape("Path", INK, 0, path(door) + " hole true"), parent="Old Wall"),
            s.entity("Round Window", shape("Ellipse", INK, 0, "hole true", (0.62, 0.62)), pos=(0.35, 3.2), parent="Old Wall"),
            s.entity("Small Window", shape("Rectangle", INK, 0, "rounding 0.1 hole true", (0.34, 0.6)), pos=(-1.45, 1.9), parent="Old Wall"),
        ]
    camera = (0, 2.2)
    rng = random.Random(12)
    things = [
        s.entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 9 pixelPerfect false bloomStrength 0.35 }",
                 f"  CameraFollow2D {{ target {s.guid('Wanderer')} offset (1 1.1) smoothing (0.25 0.35) useBounds true boundsMin {vec(START + 0.4, -5)} boundsMax {vec(END - 0.4, 12)} }}", pos=camera, tag="MainCamera"),
        s.entity("Sky", f"  SpriteRenderer {{ texture {s.asset('Textures/sky.png')} order -100 pixelsPerUnit 256 }}", scale=(3600, 10, 1), parent="Camera"),
        s.entity("Moon", shape("Ellipse", (1, 0.97, 0.88), -90, "gradient Radial gradientColor (1 0.84 0.66 1) outline 0.02 outlineColor (1 0.88 0.7 0.75) glow 1.5", (1.5, 1.5)), pos=(4.6, 2.3), parent="Camera"),
    ]
    for i in range(26):
        x, y, size = rng.uniform(-8, 8), rng.uniform(0.8, 4.3), rng.uniform(0.05, 0.13)
        if math.hypot(x - 4.6, y - 2.3) > 1.6:
            things.append(s.entity(f"Star {i}", shape("Star", (1, 0.95, 0.9, rng.uniform(0.35, 0.9)), -95, "tips 4 inner 0.35", (size, size)), pos=(x, y), parent="Camera"))
    things += [
        ridge("Far Wood", (0.62, 0.36, 0.45), -60, 0.25, 3, -0.2, 0.7, 1.7),
        ridge("Middle Wood", (0.38, 0.23, 0.38), -50, 0.45, 5, -0.7, 0.8, 2.9),
        ridge("Near Wood", (0.2, 0.14, 0.27), -40, 0.7, 8, -1.3, 0.8, 4.6),
        ground("Ground", START, RAVINE), ground("Far Ground", OVER, END),
        s.entity("Track", shape("Path", INK, -2, path([(RAVINE + 0.6, height(RAVINE) - 0.35, True), ((RAVINE + OVER) / 2, 1.6, True), (OVER - 0.6, height(OVER) - 0.35, True)]) + " closed false filled false outline 0.045 outlineColor (0.2 0.14 0.27 1)")),
        *gate(16.5),
        # A hollow in the ground, cut out of it: the grass and the wanderer's feet follow.
        s.entity("Hollow", shape("Path", INK, 0, path([(x, height(24 + x) - height(24) + up, soft) for x, up, soft in ((-3.4, 1.5, False), (-3, 0.12, True), (-1.5, -0.38, True), (0, -0.55, True), (1.5, -0.38, True), (3, 0.12, True), (3.4, 1.5, False))]) + " hole true"), pos=(24, height(24)), parent="Ground"),
        *tree("Old Tree", 6.3, 4.6, -0.7, -3), *tree("Thin Tree", 28.5, 5.2, 0.9, -3), *tree("Last Tree", 58, 4.9, -1.0, -3),
        s.entity("Raft", shape("Rectangle", INK, 3, "rounding 0.17 outline 0.04 outlineColor (0.36 0.28 0.46 1)", (1.9, 0.34)), "  RigidBody2D { type Kinematic }", "  Collider2D { shape Outline }", s.script("raft"), pos=(RAVINE + 0.6, height(RAVINE) - 0.35)),
        s.entity("Wanderer", "  RigidBody2D { }", "  Collider2D { shape Capsule size (0.5 1.5) friction 0 }", "  CharacterController2D { stepHeight 0.35 }", s.script("wanderer"), pos=(-6, height(-6) + 1), tag="Player"),
        f'entity {s.guid("Figure")} {{\n  parent {s.guid("Wanderer")}\n  prefab {s.asset("Wanderer/wanderer.json")}\n  source 0000005370696e650000000000000001\n  EntityInfo {{ name "Figure" }}\n'
        "  Transform { position (0 -0.75 0) }\n  SpriteRenderer { order 10 }\n}",
        s.entity("Lantern Light", shape("Ellipse", (1, 0.78, 0.4, 0.5), 9, "outline 0.02 outlineColor (1 0.7 0.35 0.38) glow 1.1 blend Additive", (0.2, 0.2))),
    ]
    for i, x in enumerate((1.5, 9, 9.9, 20, 33, 55, 66, 67)):  # stones to step over
        wide, high = rng.uniform(0.9, 1.5), rng.uniform(0.4, 0.56)
        things.append(s.entity(f"Stone {i + 1}", shape("Ellipse", (0.12, 0.105, 0.19), -1, "", (wide, high)), "  Collider2D { shape Outline }", pos=(x, height(x) + 0.08)))
    for i, (x, up) in enumerate(((4, 1.9), (13, 2.1), (24, 1.8), (36, 2.2), (52, 2), (64, 1.8), (77, 2.1))):
        things.append(s.entity(f"Firefly {i + 1}", shape("Ellipse", (1, 0.95, 0.55), 12, "outline 0.02 outlineColor (1 0.85 0.35 0.7) glow 0.42 blend Additive", (0.13, 0.13)), s.script("firefly"), pos=(x, height(x) + up), tag="Firefly"))
    things += [
        s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }"),
        s.entity("Count", rect((130, 32), (220, 40), (0, 0)), words("Fireflies 0 / 7", 24, "Left"), parent="Interface"),
        s.entity("Hint", rect((0, -26), (900, 40), (0.5, 1)), words("A and D or the arrows: walk     Space: jump     Hold the lantern near a firefly", 17), parent="Interface"),
        s.entity("Done", rect((0, 90), (900, 60), (0.5, 0)), words("The wood has its lights again", 32, color=(1, 0.92, 0.7, 1)), parent="Interface", active=False),
    ]
    s.scene(*things)
    for name, text in (("wanderer", WANDERER), ("firefly", FIREFLY), ("raft", RAFT)):
        s.file(f"Scripts/{name}.lua", text)
    s.file("Wanderer/wanderer.json", skeleton())
    s.file("Wanderer/wanderer.atlas", atlas())
    s.file("Wanderer/wanderer.png", parts())
    s.file("Textures/grass.png", png(128, 48, grass))
    s.file("Textures/sky.png", png(2, 256, sky))
    s.font()
    s.project()


if __name__ == "__main__":
    main()
