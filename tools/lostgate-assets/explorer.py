"""The explorer with a skeleton: the pack's figure is one still mesh, so this gives it joints, says which ones each corner follows, and makes
its clips. Everything is in the file's own space: it faces +Z, so its right side is at -X."""

from __future__ import annotations

import json
import math
import os
import struct

import numpy as np

import glb

# A name, the joint above, and where it is.
JOINTS = [("Hips", None, (0, 0.50, 0)), ("Spine", "Hips", (0, 0.62, 0)), ("Head", "Spine", (0, 0.97, 0)),
          ("Scarf", "Spine", (0, 0.98, -0.12)), ("Scarf Tip", "Scarf", (0, 0.93, -0.30))]
for side, x in (("Right", -1), ("Left", 1)):
    JOINTS += [(f"Arm {side}", "Spine", (0.20 * x, 0.89, 0)), (f"Elbow {side}", f"Arm {side}", (0.28 * x, 0.72, 0)), (f"Hand {side}", f"Elbow {side}", (0.33 * x, 0.55, 0.04)),
               (f"Thigh {side}", "Hips", (0.10 * x, 0.48, 0)), (f"Knee {side}", f"Thigh {side}", (0.10 * x, 0.29, 0.012)), (f"Foot {side}", f"Knee {side}", (0.10 * x, 0.10, 0))]
NAMES = [j[0] for j in JOINTS]
PLACE = {n: np.array(p, dtype=float) for n, _, p in JOINTS}
ABOVE = {n: a for n, a, _ in JOINTS}


def between(value: float, low: float, high: float) -> float:
    t = min(1.0, max(0.0, (value - low) / (high - low)))
    return t * t * (3 - 2 * t)


def follows(part: str, p: np.ndarray) -> dict[str, float]:
    """Which joints a corner of a part follows, and how much."""
    x, y, z = p
    side = "Right" if x < 0 else "Left"
    if part == "leg":
        k = between(y, 0.24, 0.35)
        return {f"Thigh {side}": k, f"Knee {side}": 1 - k}
    if part == "boot":
        k = between(y, 0.10, 0.20)
        return {f"Knee {side}": k, f"Foot {side}": 1 - k}
    if part == "sleeve":
        k = between(y, 0.66, 0.79)
        return {f"Arm {side}": k, f"Elbow {side}": 1 - k}
    if part == "cuff":
        return {f"Elbow {side}": 1.0}
    if part == "hand":
        return {f"Hand {side}": 1.0}
    if part == "head":
        return {"Head": 1.0}
    if part == "scarf":
        k = between(-z, 0.22, 0.42)
        return {"Scarf": 1 - k, "Scarf Tip": k}
    if part == "low":
        return {"Hips": 1.0}
    k = between(y, 0.56, 0.72)  # the coat, its belt and buttons, and the strap
    return {"Spine": k, "Hips": 1 - k}


def part_of(p: np.ndarray, color: np.ndarray) -> str:
    """What a connected piece of the figure is."""
    low, high = p.min(axis=0), p.max(axis=0)
    middle = (low + high) / 2
    red, green, blue = color
    if high[1] < 0.52 and abs(middle[0]) < 0.2:
        return "leg" if high[1] > 0.4 else "boot"
    if red > 0.5 and green < 0.1:
        return "scarf" if low[2] < -0.4 else "coat"
    if low[1] > 0.92:
        return "head"
    if abs(middle[0]) > 0.25 and high[1] < 0.95 and red > 0.6:
        return "hand"
    if abs(middle[0]) > 0.25 and high[1] < 0.95 and blue > red:
        return "sleeve" if high[1] > 0.8 else "cuff"
    if abs(middle[0]) > 0.18 and red > blue and high[1] < 0.75:
        return "low"  # the satchel
    if low[2] < -0.2 and high[1] < 0.62:
        return "low"  # the coat's tails
    return "coat"


# --- Clips ---

def about(axis: str, degrees: float) -> np.ndarray:
    h = math.radians(degrees) / 2
    q = np.zeros(4)
    q["xyz".index(axis)] = math.sin(h)
    q[3] = math.cos(h)
    return q


def times(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return np.array([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz])


def turned(q: np.ndarray, v: np.ndarray) -> np.ndarray:
    return times(times(q, np.array([*v, 0.0])), q * np.array([-1, -1, -1, 1]))[:3]


def lowest(turns: dict[str, np.ndarray]) -> float:
    """How high the lower boot's sole is, with the hips where they are at rest."""
    best = 9.0
    for side in ("Right", "Left"):
        q, p = turns.get("Hips", about("x", 0)), PLACE["Hips"]
        last = "Hips"
        for joint in (f"Thigh {side}", f"Knee {side}", f"Foot {side}"):
            p = p + turned(q, PLACE[joint] - PLACE[last])
            q = times(q, turns.get(joint, about("x", 0)))
            last = joint
        for corner in ((0, -0.10, 0.12), (0, -0.10, -0.08)):  # toe and heel
            best = min(best, (p + turned(q, np.array(corner)))[1])
    return best


def forward(degrees: float) -> np.ndarray:  # a limb that hangs down swings ahead, +Z
    return about("x", -degrees)


def stride(phase: float, reach: float, bend: float, lean: float, swing: float, elbow: float, hold: float, hop: float) -> tuple[dict, np.ndarray]:
    """One moment of walking or running: `phase` goes round from 0 to 2 pi."""
    turns = {}
    for side, s in (("Right", 0.0), ("Left", math.pi)):
        a = phase + s
        thigh, knee = reach * math.sin(a) + reach * 0.12, 8 + bend * max(0.0, math.cos(a)) ** 1.5 + 6 * max(0.0, -math.cos(a))
        turns[f"Thigh {side}"] = forward(thigh)
        turns[f"Knee {side}"] = about("x", knee)
        turns[f"Foot {side}"] = about("x", 0.75 * (thigh - knee) + 14 * max(0.0, -math.sin(a)) * reach / 40)
    turns["Arm Left"] = times(about("z", 6), forward(-swing * math.sin(phase + math.pi)))
    turns["Elbow Left"] = forward(elbow * (1 + 0.25 * math.sin(phase)))
    turns["Arm Right"] = times(about("z", -4), forward(hold - 0.25 * swing * math.sin(phase)))  # the arm with the lantern stays in front
    turns["Elbow Right"] = forward(34)
    turns["Hips"] = about("y", -5 * reach / 40 * math.sin(phase))
    turns["Spine"] = times(about("x", lean), about("y", 8 * reach / 40 * math.sin(phase)))
    turns["Head"] = times(about("x", -lean * 0.7), about("y", -3 * reach / 40 * math.sin(phase)))
    trail = 10 + lean * 2.2
    turns["Scarf"] = about("x", trail + 6 * math.sin(phase * 2))
    turns["Scarf Tip"] = times(about("x", trail * 0.5 + 9 * math.sin(phase * 2 - 1)), about("y", 6 * math.sin(phase)))
    up = PLACE["Hips"] - [0, lowest(turns), 0] + [0, hop * abs(math.sin(phase)) ** 2, 0]
    return turns, up


def idle(phase: float) -> tuple[dict, np.ndarray]:
    s = math.sin(phase)
    turns = {"Thigh Right": forward(3), "Knee Right": about("x", 6), "Foot Right": about("x", -3), "Thigh Left": forward(1), "Knee Left": about("x", 4), "Foot Left": about("x", -3),
             "Spine": about("x", 1.2 * s), "Head": times(about("x", -1.2 * s), about("y", 7 * math.sin(phase - 0.7))), "Arm Left": times(about("z", 4 + s), forward(-2 + 2 * s)),
             "Elbow Left": forward(9), "Arm Right": times(about("z", -3), forward(14 + 1.5 * s)), "Elbow Right": forward(30), "Scarf": about("x", 3 * s),
             "Scarf Tip": times(about("x", 4 * math.sin(phase - 1)), about("y", 5 * math.sin(phase)))}
    return turns, PLACE["Hips"] - [0, lowest(turns) + 0.004 * (1 - s), 0] + [0, 0.004 * (1 - s), 0]


def jump(phase: float) -> tuple[dict, np.ndarray]:
    k = between(phase, 0, 1.2)
    turns = {"Thigh Right": forward(50 * k), "Knee Right": about("x", 70 * k), "Foot Right": about("x", 18 * k), "Thigh Left": forward(-14 * k), "Knee Left": about("x", 48 * k),
             "Foot Left": about("x", 22 * k), "Spine": about("x", 6 * k), "Head": about("x", -6 * k), "Arm Left": times(about("z", 10 + 48 * k), forward(30 * k)), "Elbow Left": forward(10 + 25 * k),
             "Arm Right": times(about("z", -6 - 16 * k), forward(14 + 26 * k)), "Elbow Right": forward(34), "Scarf": about("x", 46 * k), "Scarf Tip": about("x", 18 * k)}
    return turns, PLACE["Hips"] + [0, 0.02 * k, 0]


WALK, RUN = 0.70, 0.50  # seconds for two steps
CLIPS = {"Idle": (3.4, 24, idle), "Walk": (WALK, 24, lambda a: stride(a, 27, 46, 4, 26, 16, 16, 0.0)), "Run": (RUN, 24, lambda a: stride(a, 44, 92, 13, 46, 74, 24, 0.075)),
         "Jump": (0.4, 12, lambda a: jump(a / (2 * math.pi) * 1.2))}

ANIMATOR = f"""# Ayana animator (D-190)
param = speed float 0
param = grounded bool true
event = {WALK * 0.30:.3f} step Walk
event = {WALK * 0.80:.3f} step Walk
event = {RUN * 0.30:.3f} step Run
event = {RUN * 0.80:.3f} step Run
state = Move 1
blend = Move speed : 0 Idle, 3.4 Walk, 5.8 Run
state = Air 1 Jump
once = Air
start = Move
transition = Move -> Air in 0.12 : !grounded
transition = Air -> Move in 0.14 : grounded
"""


def build(pack: str) -> bytes:
    whole = glb.read(os.path.join(pack, "glb", "character_explorer.glb"))[0].triangles[0]
    label = glb.pieces(whole)
    weight = np.zeros((len(whole.position), 3, len(NAMES)))
    for k in range(label.max() + 1):
        mine = np.nonzero(label == k)[0]
        part = part_of(whole.position[mine].reshape(-1, 3), whole.color[mine].reshape(-1, 4)[:, :3].mean(axis=0))
        for t in mine:
            for c in range(3):
                for joint, w in follows(part, whole.position[t, c]).items():
                    weight[t, c, NAMES.index(joint)] = w
    order = np.argsort(-weight.reshape(-1, len(NAMES)), axis=1)[:, :4]
    strong = np.take_along_axis(weight.reshape(-1, len(NAMES)), order, axis=1)
    strong = np.round(strong / strong.sum(axis=1, keepdims=True) * 65535)
    strong[:, 0] += 65535 - strong.sum(axis=1)
    rows = np.concatenate([np.round(whole.position.reshape(-1, 3), 5), np.round(whole.normal.reshape(-1, 3), 3), np.round(np.clip(whole.color, 0, 1).reshape(-1, 4) * 65535), order, strong], axis=1)
    unique, index = np.unique(rows, axis=0, return_inverse=True)

    views, accessors, blob = [], [], bytearray()

    def add(array: np.ndarray, kind: int, shape: str, **more) -> int:
        while len(blob) % 4:
            blob.append(0)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": array.nbytes})
        blob.extend(array.tobytes())
        accessors.append({"bufferView": len(views) - 1, "componentType": kind, "count": len(array), "type": shape, **more})
        return len(accessors) - 1

    p = unique[:, :3].astype("<f4")
    mesh = {"name": "Explorer", "primitives": [{"material": 0, "indices": add(index.reshape(-1).astype("<u2"), 5123, "SCALAR"), "attributes": {
        "POSITION": add(p, 5126, "VEC3", min=p.min(axis=0).tolist(), max=p.max(axis=0).tolist()), "NORMAL": add(unique[:, 3:6].astype("<f4"), 5126, "VEC3"),
        "COLOR_0": add(unique[:, 6:10].astype("<u2"), 5123, "VEC4", normalized=True), "JOINTS_0": add(unique[:, 10:14].astype("u1"), 5121, "VEC4"),
        "WEIGHTS_0": add(unique[:, 14:18].astype("<u2"), 5123, "VEC4", normalized=True)}}]}
    binds = np.zeros((len(NAMES), 16), dtype="<f4")
    for i, n in enumerate(NAMES):
        m = np.eye(4)
        m[3, :3] = -PLACE[n]  # by columns
        binds[i] = m.reshape(-1)
    nodes = []
    for n in NAMES:
        at = PLACE[n] - (PLACE[ABOVE[n]] if ABOVE[n] else 0)
        node = {"name": n, "translation": [round(float(v), 5) for v in at]}
        under = [NAMES.index(c) for c in NAMES if ABOVE[c] == n]
        nodes.append({**node, "children": under} if under else node)
    nodes.append({"name": "Figure", "mesh": 0, "skin": 0})

    animations = []
    for name, (seconds, keys, moment) in CLIPS.items():
        when = np.linspace(0, seconds, keys + 1).astype("<f4")
        poses = [moment(i / keys * 2 * math.pi) for i in range(keys + 1)]
        clock = add(when, 5126, "SCALAR", min=[0.0], max=[float(when[-1])])
        samplers, channels = [], []
        for joint in NAMES:
            if not any(joint in turns for turns, _ in poses):
                continue
            q = np.array([turns.get(joint, about("x", 0)) for turns, _ in poses], dtype="<f4")
            samplers.append({"input": clock, "output": add(np.round(q, 5).astype("<f4"), 5126, "VEC4"), "interpolation": "LINEAR"})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": NAMES.index(joint), "path": "rotation"}})
        samplers.append({"input": clock, "output": add(np.round(np.array([up for _, up in poses]), 5).astype("<f4"), 5126, "VEC3"), "interpolation": "LINEAR"})
        channels.append({"sampler": len(samplers) - 1, "target": {"node": 0, "path": "translation"}})
        animations.append({"name": name, "samplers": samplers, "channels": channels})
    skin = {"joints": list(range(len(NAMES))), "inverseBindMatrices": add(binds, 5126, "MAT4")}
    while len(blob) % 4:
        blob.append(0)
    doc = {"asset": {"version": "2.0", "generator": "Ayana lostgate-assets"}, "scene": 0, "scenes": [{"nodes": [0, len(NAMES)]}], "nodes": nodes, "meshes": [mesh], "skins": [skin],
           "animations": animations, "materials": [{"name": "PL_Surface", **glb.MATERIALS["PL_Surface"]}], "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    return struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(blob), len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + bytes(blob)
