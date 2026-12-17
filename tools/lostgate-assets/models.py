"""The sample's models: the Polyland pack's, with the explorer taken apart so that it can walk, and a few more in its style."""

from __future__ import annotations

import colorsys
import os

import numpy as np

import glb
from glb import Node, Triangles, flat

# As they are in the pack.
PLAIN = ["tree_maple_red", "tree_maple_orange", "tree_maple_yellow", "tree_maple_large", "tree_young", "pine_tall", "pine_medium", "pine_small",
         "boulder_large", "boulder_medium", "boulder_tall", "rock_small", "rock_cluster", "river_stones", "signpost", "fence_section", "fence_broken",
         "lantern_post", "bridge_stone_arch", "ruins_gate", "ruins_wall", "ruins_column", "mushroom_red", "mushroom_cluster", "grass_clump",
         "grass_clump_dry", "flowers_daisy", "autumn_shrub", "leaf_pile", "fallen_leaves", "waterfall"]

TURN = np.diag([-1.0, 1.0, -1.0, 1.0])  # half a turn: the pack's explorer faces +Z, and objects in Ayana look along -Z


def linear(hex_color: str) -> np.ndarray:
    c = np.array([int(hex_color[i:i + 2], 16) / 255 for i in (0, 2, 4)])
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def varied(rng, color: np.ndarray, count: int, by: float = 0.12) -> np.ndarray:
    """A color for each triangle, a little different from the next, as the pack's are."""
    out = np.empty((count, 3))
    for i in range(count):
        h, s, v = colorsys.rgb_to_hsv(*color)
        out[i] = colorsys.hsv_to_rgb((h + rng.uniform(-0.015, 0.015)) % 1, min(1, s * rng.uniform(1 - by, 1 + by)), min(1, v * rng.uniform(1 - by, 1 + by)))
    return out


def explorer(pack: str) -> bytes:
    whole = glb.read(os.path.join(pack, "glb", "character_explorer.glb"))[0].triangles[0]
    label = glb.pieces(whole)
    # Where each part turns, in the file's own space (it faces +Z): x, y, z.
    pivots = {"Body": (0, 0, 0), "Head": (0, 0.97, 0), "Scarf": (0, 0.98, -0.12), "Arm Right": (-0.2, 0.89, 0), "Arm Left": (0.2, 0.89, 0),
              "Leg Right": (-0.1, 0.46, 0), "Leg Left": (0.1, 0.46, 0)}
    belongs = np.empty(len(whole.position), dtype=object)
    for k in range(label.max() + 1):
        mine = label == k
        p = whole.position[mine].reshape(-1, 3)
        low, high, middle = p.min(axis=0), p.max(axis=0), (p.min(axis=0) + p.max(axis=0)) / 2
        red, green, blue = whole.color[mine].reshape(-1, 4)[:, :3].mean(axis=0)
        side = "Right" if middle[0] < 0 else "Left"
        if high[1] < 0.52 and abs(middle[0]) < 0.2:
            part = f"Leg {side}"
        elif red > 0.5 and green < 0.1 and low[2] < -0.4:
            part = "Scarf"  # its tails
        elif low[1] > 0.92 and not (red > 0.5 and green < 0.1):
            part = "Head"
        elif abs(middle[0]) > 0.25 and high[1] < 0.95 and (blue > red or red > 0.6):
            part = f"Arm {side}"
        else:
            part = "Body"
        belongs[mine] = part
    nodes = []
    for name, pivot in pivots.items():
        away = np.eye(4)
        away[:3, 3] = -np.array(pivot, dtype=np.float64)
        nodes.append(Node(name, [whole.pick(belongs == name).moved(TURN @ away)], tuple((TURN @ np.array([*pivot, 1.0]))[:3])))
    return glb.write(nodes)


def leaves(pack: str) -> bytes:
    """Single leaves from the pack's fallen ones, lying flat around their middle."""
    t = glb.read(os.path.join(pack, "glb", "fallen_leaves.glb"))[0].triangles[0]
    label = glb.pieces(t)
    nodes = []
    for k in (0, 5, 9, 14, 20, 27):
        leaf = t.pick(label == k)
        p = leaf.position.reshape(-1, 3)
        middle = np.eye(4)
        middle[:3, 3] = -(p.min(axis=0) + p.max(axis=0)) / 2
        nodes.append(Node(f"Leaf {len(nodes) + 1}", [leaf.moved(middle)]))
    return glb.write(nodes)


def terrain_of(nodes: list[Node]) -> Triangles:
    """The demo scene's ground, in the world."""
    return facing_up(nodes, "terrain")


def facing_up(nodes: list[Node], mesh: str) -> Triangles:
    """A flat-lying mesh of the demo scene, in the world. In the file, the path's, the stream bed's and the water's triangles face down."""
    node = next(n for n in nodes if n.mesh == mesh)
    t = node.triangles[0].moved(node.matrix)
    p = t.position.copy()
    down = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])[:, 1] < 0
    p[down] = p[down][:, ::-1]
    return flat(t.material, p, t.color.mean(axis=1))


class Ground:
    """How high the ground is."""

    def __init__(self, terrain: Triangles):
        self.p = terrain.position
        self.low, self.high = self.p[:, :, [0, 2]].min(axis=1), self.p[:, :, [0, 2]].max(axis=1)

    def at(self, x: float, z: float) -> float:
        near = np.nonzero((self.low[:, 0] <= x + 1e-6) & (self.high[:, 0] >= x - 1e-6) & (self.low[:, 1] <= z + 1e-6) & (self.high[:, 1] >= z - 1e-6))[0]
        best = None
        for a, b, c in self.p[near]:
            d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
            if abs(d) < 1e-12:
                continue
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d
            v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d
            if min(u, v, 1 - u - v) >= -1e-4:
                y = u * a[1] + v * b[1] + (1 - u - v) * c[1]
                best = y if best is None else max(best, y)
        return 0.0 if best is None else float(best)


def graded(terrain: Triangles, line, width: float, side: float = 1.5) -> Triangles:
    """The ground with a path laid over it: along `line` (x, y, z) it's as high as the line says, easing off to the sides."""
    line = np.asarray(line, dtype=np.float64)

    def place(x: np.ndarray, z: np.ndarray):
        best, height = np.full(x.shape, np.inf), np.zeros(x.shape)
        for a, b in zip(line, line[1:]):
            d = b - a
            t = np.clip(((x - a[0]) * d[0] + (z - a[2]) * d[2]) / (d[0] ** 2 + d[2] ** 2), 0, 1)
            away = np.hypot(x - a[0] - t * d[0], z - a[2] - t * d[2])
            nearer = away < best
            best, height = np.where(nearer, away, best), np.where(nearer, a[1] + t * d[1], height)
        return best, height

    p = terrain.position.copy()
    away, height = place(p[..., 0], p[..., 2])
    k = np.clip((width + side - away) / side, 0, 1)
    k = k * k * (3 - 2 * k)
    p[..., 1] = p[..., 1] * (1 - k) + height * k
    color = terrain.color.mean(axis=1)
    earth = (color[:, 0] > 0.4) & (color[:, 0] > color[:, 1] * 1.15) & (color[:, 0] > color[:, 2] * 1.6)  # what's path already
    middle = p.mean(axis=1)
    on = place(middle[:, 0], middle[:, 2])[0] < width
    rng = np.random.default_rng(3)
    color[on & ~earth] = color[earth][rng.integers(earth.sum(), size=int((on & ~earth).sum()))]
    return flat("PL_Surface", p, color)


def steps(count: int, rise: float, run: float, width: float) -> bytes:
    """Stone steps going up along +X from the origin, each of two or three blocks, with moss here and there."""
    rng = np.random.default_rng(17)
    position, color = [], []
    stone, moss = [linear(c) for c in ("948c8c", "a39a94", "878083")], linear("7fa044")
    for i in range(count):
        cuts = np.linspace(-width / 2, width / 2, rng.integers(2, 4) + 1)
        cuts[1:-1] += rng.uniform(-0.2, 0.2, len(cuts) - 2)
        for a, b in zip(cuts, cuts[1:]):
            high = rise * (i + 1) + 0.5
            p, c = block(rng, (run + 0.12, high, b - a - 0.02), 0.035, stone[rng.integers(3)], moss if rng.random() < 0.25 else None, 0.012)
            position.append(p + [run * (i + 0.5), -0.5, (a + b) / 2])
            color.append(c)
    return glb.write([Node("bridge_steps", [flat("PL_Surface", np.concatenate(position), np.concatenate(color))])])


def hills(middle, half: float) -> bytes:
    """Wooded hills around the ground's square, so that the world doesn't end at its edge."""
    rng = np.random.default_rng(12)
    around, out = 72, 7
    angle = np.linspace(0, 2 * np.pi, around, endpoint=False)
    reach = half / np.maximum(np.abs(np.cos(angle)), np.abs(np.sin(angle)))  # to the square's edge that way
    rings = []
    for r in range(out):
        far = r / (out - 1)
        away = reach * (0.94 + 0.02 * r) + far ** 1.4 * 130
        height = -1.6 + 0.8 * r + far * (13 + 9 * np.sin(angle * 3 + 1) + 6 * np.sin(angle * 7)) + rng.uniform(-1, 1, around) * (0.4 + 3.5 * far)
        rings.append(np.stack([middle[0] + np.cos(angle) * away, height, middle[1] + np.sin(angle) * away], axis=1))
    position, color = [], []
    looks = [linear(c) for c in ("5d7f3a", "6f8a3e", "b5652a", "c98a2e", "8d4a2a", "3f5d3a")]
    for r in range(out - 1):
        for i in range(around):
            j = (i + 1) % around
            a, b, c, d = rings[r][i], rings[r][j], rings[r + 1][i], rings[r + 1][j]
            base = looks[0] if r < 2 else looks[rng.integers(len(looks))]
            for three in ((a, c, b), (b, c, d)):
                t = np.array(three)
                if np.cross(t[1] - t[0], t[2] - t[0])[1] < 0:
                    t = t[::-1]
                position.append(t)
                color.append(varied(rng, base, 1)[0])
    return glb.write([Node("hills", [flat("PL_Surface", position, color)])])


def block(rng, size, bevel: float, color: np.ndarray, top: np.ndarray | None = None, rough: float = 0.0):
    """A stone block with cut edges, standing on y = 0."""
    x, y, z = size[0] / 2, size[1], size[2] / 2
    b = bevel
    corners = []
    for sx in (-1, 1):
        for sy in (0, 1):
            for sz in (-1, 1):
                off = rng.uniform(-rough, rough, 3)
                inner = np.array([sx * (x - b), sy * (y - 2 * b) + b, sz * (z - b)]) + off
                corners.append([inner + [sx * b, 0, 0], inner + [0, (2 * sy - 1) * b, 0], inner + [0, 0, sz * b]])
    c = np.array(corners)
    quads = [[c[4][0], c[6][0], c[7][0], c[5][0]], [c[0][0], c[1][0], c[3][0], c[2][0]], [c[2][1], c[3][1], c[7][1], c[6][1]],
             [c[0][1], c[4][1], c[5][1], c[1][1]], [c[1][2], c[5][2], c[7][2], c[3][2]], [c[0][2], c[2][2], c[6][2], c[4][2]]]
    for a, o, k in [(i, i | 4, (2, 1)) for i in (0, 1, 2, 3)] + [(i, i | 2, (0, 2)) for i in (0, 1, 4, 5)] + [(i, i | 1, (0, 1)) for i in (0, 2, 4, 6)]:
        quads.append([c[a][k[0]], c[o][k[0]], c[o][k[1]], c[a][k[1]]])
    tris = [t for q in quads for t in ((q[0], q[1], q[2]), (q[0], q[2], q[3]))] + [tuple(v) for v in c]
    middle = np.array([0, y / 2, 0])
    out = []
    for t in tris:
        t = np.array(t)
        n = np.cross(t[1] - t[0], t[2] - t[0])
        out.append(t[::-1] if np.dot(n, t.mean(axis=0) - middle) < 0 else t)
    position = np.array(out)
    n = np.cross(position[:, 1] - position[:, 0], position[:, 2] - position[:, 0])
    up = n[:, 1] / np.maximum(np.linalg.norm(n, axis=1), 1e-9)
    shade = varied(rng, color, len(position))
    if top is not None:
        shade = np.where((up > 0.5)[:, None], varied(rng, top, len(position)), shade)
    return position, shade


def slab() -> bytes:
    """A floating stone: an old block with moss on top and glowing runes around it."""
    rng = np.random.default_rng(4)
    p, c = block(rng, (2.4, 0.45, 2.4), 0.09, linear("8f8799"), linear("7fa044"), 0.03)
    under, shade = block(rng, (1.5, 0.35, 1.5), 0.12, linear("6f687c"), None, 0.05)
    glow = []
    for turn in range(4):
        cos, sin = [1, 0, -1, 0][turn], [0, 1, 0, -1][turn]
        for x in (-0.7, -0.25, 0.25, 0.7):
            q, _ = block(rng, (0.16, 0.12, 0.03), 0.006, np.ones(3))
            q = q + [x, 0.16, 1.2]
            glow.append(np.stack([q[..., 0] * cos + q[..., 2] * sin, q[..., 1], q[..., 2] * cos - q[..., 0] * sin], axis=-1))
    g = np.concatenate(glow)
    return glb.write([Node("slab", [flat("PL_Surface", np.concatenate([p, under - [0, 0.3, 0]]), np.concatenate([c, shade])),
                                    flat("PL_Glow", g, np.ones((len(g), 3)))])])


def star() -> bytes:
    """The compass star that the explorer collects: eight points, thick in the middle."""
    tris, color = [], []
    gold, dark = linear("ffd257"), linear("e08a1e")
    front, back = np.array([0, 0, 0.09]), np.array([0, 0, -0.09])
    ring = []
    for i in range(16):
        a = i / 16 * 2 * np.pi
        r = 0.36 if i % 4 == 0 else 0.23 if i % 2 == 0 else 0.1
        ring.append(np.array([np.sin(a) * r, np.cos(a) * r, 0]))
    for i in range(16):
        a, b = ring[i], ring[(i + 1) % 16]
        tris += [(front, b, a), (back, a, b)]
        color += [gold if i % 2 else dark] * 2
    return glb.write([Node("star", [flat("LG_Star", tris, color)])])


def portal() -> bytes:
    """The light in the open gate: an upright pane with a round top, brighter in the middle."""
    outline = [(-1.0, 0.0)] + [(-1.0, 2.0)] + [(np.cos(a) * 1.0, 2.0 + np.sin(a) * 1.0) for a in np.linspace(np.pi, 0, 13)[1:-1]] + [(1.0, 2.0), (1.0, 0.0)]
    middle = np.array([0, 1.5, 0])
    position, color = [], []
    for (x0, y0), (x1, y1) in zip(outline, outline[1:] + outline[:1]):
        position.append([middle, [x1, y1, 0], [x0, y0, 0]])
        color.append([[1, 1, 1, 0.85], [0.5, 0.8, 1, 0.25], [0.5, 0.8, 1, 0.25]])
    p = np.array([[np.asarray(v, dtype=float) for v in t] for t in position])
    return glb.write([Node("portal", [flat("LG_Portal", p, np.array(color, dtype=float))])])


def lantern(pack: str) -> bytes:
    """The explorer's lantern, hanging from where the hand holds it."""
    node = glb.read(os.path.join(pack, "glb", "hand_lantern.glb"))[0]
    high = max(t.position[..., 1].max() for t in node.triangles)
    m = np.diag([0.62, 0.62, 0.62, 1.0])
    m[1, 3] = -high * 0.62 + 0.02
    return glb.write([Node("lantern", [t.moved(m) for t in node.triangles])])


def water_of(nodes: list[Node]) -> bytes:
    return glb.write([Node("water", [facing_up(nodes, "water")])])


def plain(pack: str, name: str) -> bytes:
    node = glb.read(os.path.join(pack, "glb", name + ".glb"))[0]
    return glb.write([Node(name, node.triangles)])
