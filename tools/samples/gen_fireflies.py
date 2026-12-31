#!/usr/bin/env python3
"""Writes the Fireflies sample (TODO 8.8, D-432): a small garden at night, made only with Flow. Each firefly that's caught lights a lantern, and when all
of them glow the gate opens.

    python tools/samples/gen_fireflies.py

Writes samples/Fireflies/: the scene, the graphs and the scripts that Flow writes from them, sounds, and copies the explorer from samples/LostGate and the
font from samples/Sandbox. ayana-flow writes the scripts: AYANA_FLOW and AYANA_MANIFEST say where it and the manifest are, else build/*/ is looked in.
Run it again after changing something here; the output is the same every time.
"""

import glob
import math
import os
import random
import subprocess
import sys
import tempfile

import gen_dustrelay as d
import gen_threshold as t
from kit import ROOT, Sample, rect, turn, vec, words

s = Sample("Fireflies")
MANY = 8
RADIUS = 9.0  # of the lawn that one can walk on
GATE = (0, 0, -10.4)

# The graphs. In each, what comes next goes to the right, and values are under what uses them.
GRAPHS = {
    # --- Nodes of our own (D-430): the other graphs use them as one node ---
    "Near": """
node 1 node_input 0 0
  name = "who"
  type = "object"
node 2 node_input 0 320
  name = "far"
  value = 1
node 3 object.position 240 0
  object <- 1 result
node 4 object.position 240 160
node 5 distance 480 0
  a <- 3 result
  b <- 4 result
node 6 less 720 0
  a <- 5 result
  b <- 2 result
node 7 node_output 960 0
  name = "yes"
  value <- 6 result
""",
    "Say": """
node 1 node_start 0 0
  then -> 2
node 2 ui.set_text 240 0
  name = "Message"
  text <- 3 result
  then -> 4
node 3 node_input 0 160
  name = "words"
  type = "text"
  value = ""
node 4 wait 480 0
  seconds <- 5 result
  then -> 6
node 5 node_input 240 160
  name = "seconds"
  value = 4
node 6 ui.set_text 720 0
  name = "Message"
  text = ""
""",
    # --- What the things in the garden do ---
    "Walk": """
variable speed number 3.4 1 6 0.1
  hint "How fast you walk"
variable stop number 9
variable walking bool false
variable way vector (0 0 0)

node 1 update -480 0
  then -> 9
node 9 set -240 0
  variable = "way"
  value <- 5 result
  note "The arrows, WASD, or a gamepad's stick"
  then -> 2
node 2 if 240 0
  condition <- 3 result
  then -> 10
  else -> 20
node 3 greater 0 160
  a <- 4 result
  b = 0.1
node 4 length -240 160
  vector <- 30 result
node 30 get -480 320
  variable = "way"
node 5 vector -480 160
  x <- 6 x
  z <- 7 result
node 6 split -960 160
  vector <- 8 result
node 7 negative -720 320
  a <- 6 y
node 8 input.action_vector -1200 160
  action = "move"
node 10 object.look_at 480 -160
  point <- 11 result
  note "The model looks the other way"
  then -> 12
node 11 subtract 240 -320
  a <- 13 result
  b <- 30 result
node 13 object.position 0 -320
node 12 if 720 -160
  condition <- 14 result
  note "The lawn ends here"
  then -> 18
  after -> 22
node 14 less 480 -480
  a <- 15 result
  b <- 24 result
node 15 length 240 -480
  vector <- 16 result
node 16 add 0 -480
  a <- 13 result
  b <- 17 result
node 17 scale -240 -480
  vector <- 30 result
  by <- 19 result
node 19 multiply -480 -480
  a <- 1 seconds
  b <- 25 result
node 24 get 240 -640
  variable = "stop"
node 25 get -720 -480
  variable = "speed"
node 18 object.position.set 960 -320
  position <- 16 result
node 22 if 960 -80
  condition <- 23 result
  then -> 26
node 23 not 720 80
  a <- 27 result
node 27 get 480 80
  variable = "walking"
node 26 object.play_clip 1200 -80
  clip = "Walk"
  then -> 28
node 28 set 1440 -80
  variable = "walking"
  value = true
node 20 if 480 240
  condition <- 27 result
  then -> 21
node 21 object.play_clip 720 240
  clip = "Idle"
  then -> 29
node 29 set 960 240
  variable = "walking"
  value = false
""",
    "Firefly": """
variable pace number 40 10 120 1
  hint "How fast it flies, in degrees a second"
variable home vector (0 0 0)
variable turn number 0
variable caught bool false

node 1 start 0 0
  then -> 2
node 2 set 240 0
  variable = "home"
  value <- 3 result
  then -> 4
node 3 object.position 0 160
node 4 game.random 480 0
  lowest = 0
  highest = 360
  note "Each begins somewhere else on its round"
  then -> 5
node 5 set 720 0
  variable = "turn"
  value <- 4 result
node 6 update 0 480
  then -> 7
node 7 if 240 480
  condition <- 8 result
  note "A caught one only fades away"
  then -> 10
node 8 not 0 640
  a <- 9 result
node 9 get -240 640
  variable = "caught"
node 10 change 480 480
  variable = "turn"
  by <- 11 result
  then -> 13
node 11 multiply 240 720
  a <- 6 seconds
  b <- 12 result
node 12 get 0 800
  variable = "pace"
node 13 object.position.set 720 480
  position <- 14 result
  then -> 22
node 14 add 480 720
  a <- 15 result
  b <- 16 result
node 15 get 240 880
  variable = "home"
node 16 vector 240 1040
  x <- 17 result
  y <- 18 result
  z <- 19 result
node 17 cosine 0 1040
  a <- 20 result
node 18 multiply 0 1200
  a <- 21 result
  b = 0.35
node 19 sine 0 1360
  a <- 20 result
node 20 get -480 1200
  variable = "turn"
node 21 sine -240 1200
  a <- 23 result
node 23 multiply -360 1360
  a <- 20 result
  b = 3
node 22 if 960 480
  condition <- 24 yes
  then -> 26
node 24 own.near 720 720
  who <- 25 result
  far = 2
node 25 scene.find_tag 480 960
  tag = "Player"
node 26 set 1200 480
  variable = "caught"
  value = true
  then -> 27
node 27 audio.play 1440 480
  path = "Sounds/catch.wav"
  volume = 0.6
  then -> 28
node 28 send 1680 480
  name = "caught"
  then -> 29
node 29 animate_vector 1920 480
  field = "scale"
  to = (0.01 0.01 0.01)
  seconds = 0.5
  done -> 30
node 30 object.destroy 2160 560
""",
    "Lantern": """
variable number number 1
  hint "Lit when this many are caught"

node 1 message 0 0
  name = "lit"
  type = "number"
  then -> 2
node 2 if 240 0
  condition <- 3 result
  then -> 5
node 3 equals 0 160
  a <- 1 value
  b <- 4 result
node 4 get -240 240
  variable = "number"
node 5 animate_vector 480 0
  field = "scale"
  to = (0.42 0.42 0.42)
  seconds = 0.8
  ease = "back"
  then -> 6
node 6 animate 720 0
  field = "Light.intensity"
  to = 5
  seconds = 1.2
""",
    "Garden": """
variable count number 0
variable many number MANY

node 1 start 0 0
  then -> 2
node 2 screen.fade 240 0
  alpha = 0
  seconds = 1.5
  then -> 3
node 3 own.say 480 0
  words = "Catch the fireflies. Walk with WASD or the arrows."
  seconds = 6
node 4 message 0 320
  name = "caught"
  then -> 5
node 5 change 240 320
  variable = "count"
  then -> 6
node 6 ui.set_text 480 320
  name = "Count"
  text <- 7 result
  then -> 10
node 7 join 240 480
  a <- 8 result
  b = " of "
  c <- 9 result
node 8 get 0 480
  variable = "count"
node 9 get 0 640
  variable = "many"
node 10 print 720 320
  message <- 7 result
  then -> 11
node 11 send 960 320
  name = "lit"
  value <- 8 result
  then -> 12
node 12 if 1200 320
  condition <- 13 result
  then -> 14
node 13 at_least 960 480
  a <- 8 result
  b <- 9 result
node 14 send 1440 320
  name = "all_lit"
  then -> 15
node 15 audio.play 1680 320
  path = "Sounds/open.wav"
  volume = 0.7
  then -> 16
node 16 own.say 1920 320
  words = "Every lantern glows, and the gate is open."
  seconds = 5
""",
    "Leaf": """
variable aside number 1
  hint "How far this half of the gate goes, and which way"

node 1 message 0 0
  name = "all_lit"
  then -> 2
node 2 wait 240 0
  then -> 3
node 3 animate 480 0
  field = "position.x"
  to <- 4 result
  seconds = 2
node 4 get 240 160
  variable = "aside"
""",
    "Way Out": """
variable open bool false

node 1 message 0 0
  name = "all_lit"
  then -> 2
node 2 set 240 0
  variable = "open"
  value = true
node 3 update 0 320
  then -> 4
node 4 if 240 320
  condition <- 5 result
  then -> 9
node 5 and 0 480
  a <- 6 result
  b <- 7 yes
node 6 get -240 480
  variable = "open"
node 7 own.near -240 640
  who <- 8 result
  far = 3
node 8 scene.find_tag -480 640
  tag = "Player"
node 9 set 480 320
  variable = "open"
  value = false
  then -> 10
node 10 print 720 320
  message = "Good night"
  then -> 11
node 11 ui.set_text 960 320
  name = "Message"
  text = "Good night"
  then -> 12
node 12 screen.fade 1200 320
  alpha = 1
  seconds = 3
  then -> 13
node 13 wait 1440 320
  seconds = 4
  then -> 14
node 14 game.restart 1680 320
""",
    "Follow": """
variable away vector (0 7.6 9.4)
  hint "From what it looks at to where it stays"

node 1 late_update 0 0
  then -> 2
node 2 object.position.set 240 0
  position <- 3 result
  note "Only part of the way, so that the garden stays in view"
node 3 add 0 160
  a <- 4 result
  b <- 5 result
node 4 scale -240 160
  vector <- 6 result
  by = 0.55
node 5 get -240 320
  variable = "away"
node 6 object.position -480 160
  object <- 7 result
node 7 scene.find_tag -720 160
  tag = "Player"
""",
}
SHOWN = {"speed", "pace", "number", "aside", "away"}  # in the Inspector


def graph(name: str) -> str:
    lines = GRAPHS[name].strip("\n").replace("MANY", str(MANY)).splitlines()
    out = ["flow 1", "language lua", ""]
    for line in lines:
        w = line.split()
        if line.startswith("variable ") and w[1] in SHOWN:
            most = 4 if w[2] == "number" else len(w)
            out.append(" ".join(w[:most]))
            out.append("  shown")
            if len(w) > most:
                out.append("  range " + " ".join(w[most:]))
        else:
            out.append(line)
    return "\n".join(out) + "\n"


def is_node(name: str) -> bool:
    return " node_output " in GRAPHS[name] or " node_start " in GRAPHS[name]


def flow_tool() -> list:
    """ayana-flow and the manifest it reads."""
    exe = ".exe" if os.name == "nt" else ""
    tools = [os.environ.get("AYANA_FLOW")] if os.environ.get("AYANA_FLOW") else sorted(glob.glob(os.path.join(ROOT, "build", "*", "bin", "ayana-flow" + exe)), key=os.path.getmtime)
    if not tools:
        sys.exit("ayana-flow writes the scripts: build it first, or say where it is with AYANA_FLOW")
    manifest = os.environ.get("AYANA_MANIFEST") or os.path.join(os.path.dirname(os.path.dirname(tools[-1])), "ayana-manifest.json")
    return [tools[-1], "--manifest", manifest]


def graphs() -> None:
    with tempfile.TemporaryDirectory(prefix="ayana-fireflies-") as tmp:
        for name in GRAPHS:
            with open(os.path.join(tmp, name + ".flow"), "w", encoding="utf-8", newline="\n") as fh:
                fh.write(graph(name))
        for name in GRAPHS:
            s.file(f"Flow/{name}.flow", graph(name))
            if is_node(name):
                continue
            out = os.path.join(tmp, name + ".lua")
            r = subprocess.run([*flow_tool(), os.path.join(tmp, name + ".flow"), "--out", out], capture_output=True, text=True)
            if r.returncode:
                sys.exit(f"{name}: {r.stdout}{r.stderr}")
            with open(out, encoding="utf-8") as fh:
                s.file(f"Flow/{name}.lua", fh.read())


def runs(name: str, **values) -> str:
    made = " ".join(f'{{ name "{k}" type Number number {v:g} }}' for k, v in values.items())
    return f'  Scripts {{ entries [ {{ id {s.guid("script", name)} language Lua path {s.asset(f"Flow/{name}.lua")} className "" enabled true properties [ {made} ] }} ] }}'


def look(mesh: str, color, rough=0.95, more="") -> str:
    return f"  MeshRenderer {{ mesh {mesh} material {{ baseColor {vec(*color)} roughness {rough:g} }}{more} }}"


def glow(name: str) -> str:
    return f"  MeshRenderer {{ mesh Sphere castShadows false materialAsset {s.asset(f'Materials/{name}.material')} }}"


def garden():
    pick = random.Random(8)
    yield s.entity("Camera", "  CameraComponent { mode Perspective fovYDegrees 48 farPlane 120 bloomStrength 0.35 }", runs("Follow"), pos=(0, 7.6, 9.4), rot=turn((1, 0, 0), -39))
    yield s.entity("Sky", "  Environment3D { skyTop (0.03 0.05 0.14) skyHorizon (0.12 0.17 0.32) skyGround (0.01 0.012 0.02) ambientSky (0.24 0.32 0.55) ambientGround (0.1 0.12 0.16) "
                          "ambientStrength 0.8 fogColor (0.07 0.1 0.2) fogDensity 0.012 sunGlow 0.2 }", "  PostProcessing3D { ambientOcclusion 0.8 contrast 1.05 vignette 0.25 }")
    yield s.entity("Moon", "  Light { color (0.55 0.68 1) intensity 1.1 shadowDistance 40 }", rot=turn((1, 0, 0), -58))
    yield s.entity("Garden", runs("Garden"))
    yield s.entity("Player", f"  MeshRenderer {{ model {s.asset('Models/explorer.glb')} material {{ baseColor (1 1 1) }} }}", '  Animator3D { clip "Idle" }',
                   "  Light { kind Point color (1 0.82 0.6) intensity 1.4 range 5 }", runs("Walk"), tag="Player")
    # The lawn, with stones along its edge.
    yield s.entity("Ground", look("Cylinder", (0.05, 0.09, 0.06)), pos=(0, -0.6, 0), scale=(60, 1, 60))
    yield s.entity("Lawn", look("Cylinder", (0.12, 0.26, 0.12)), pos=(0, -0.5, 0), scale=(21, 1, 21))
    yield s.entity("Path", look("Cube", (0.34, 0.31, 0.27)), pos=(0, -0.48, -9.6), scale=(2.4, 1, 7))
    for i in range(44):
        a = 2 * math.pi * i / 44
        x, z = 10.3 * math.sin(a), 10.3 * math.cos(a)
        if z < -8 and abs(x) < 2.6:
            continue
        big = pick.uniform(0.7, 1.15)
        yield s.entity(f"Stone {i}", look("Rock", (0.25, 0.27, 0.3)), pos=(x, 0.1, z), scale=(big, big * 0.8, big), rot=turn((0, 1, 0), pick.uniform(0, 360)))
    for i in range(34):
        a, far, tall = pick.uniform(0, 2 * math.pi), pick.uniform(12.5, 22), pick.uniform(2.6, 5)
        x, z = far * math.sin(a), far * math.cos(a)
        if (abs(x) < 3 and z < 0) or z > 9:  # the way out, and what's between the garden and the camera
            continue
        yield s.entity(f"Pine {i}", look("Cone", (0.05, 0.13, 0.09)), pos=(x, tall / 2 - 0.1, z), scale=(tall * 0.45, tall, tall * 0.45))
    # The gate: two posts, and two halves that go aside.
    for side in (-1, 1):
        yield s.entity(f"Gate Post {side:+d}", look("Cube", (0.3, 0.3, 0.34)), pos=(side * 1.6, 1.1, GATE[2]), scale=(0.5, 2.4, 0.5))
        yield s.entity(f"Gate {side:+d}", look("Cube", (0.32, 0.2, 0.12)), runs("Leaf", aside=side * 2.05), pos=(side * 0.68, 0.85, GATE[2]), scale=(1.34, 1.7, 0.14))
    yield s.entity("Way Out", runs("Way Out"), pos=GATE)
    # The lanterns, lit in the order they stand in, from the left of the gate round to its right.
    for i in range(MANY):
        a = math.pi + 2 * math.pi * (i + 0.5) / MANY
        x, z = 7.6 * math.sin(a), 7.6 * math.cos(a)
        yield s.entity(f"Post {i + 1}", look("Cylinder", (0.16, 0.13, 0.12)), pos=(x, 0.6, z), scale=(0.14, 1.2, 0.14))
        yield s.entity(f"Lantern {i + 1}", glow("lantern"), "  Light { kind Point color (1 0.72 0.36) intensity 0 range 6 shadows false }", runs("Lantern", number=i + 1), pos=(x, 1.4, z), scale=(0.02, 0.02, 0.02))
    for i in range(MANY):
        a = 2 * math.pi * (i + 0.2) / MANY
        far = 3.0 if i % 2 else 5.6
        yield s.entity(f"Firefly {i + 1}", glow("firefly"), "  Light { kind Point color (0.75 1 0.4) intensity 1.6 range 3.2 }", runs("Firefly", pace=35 + 6 * i),
                       pos=(far * math.sin(a), 1.1, far * math.cos(a)), scale=(0.16, 0.16, 0.16))
    yield s.entity("Hud", "  UiCanvas { resolution (1280 720) order 0 }")
    yield s.entity("Count", rect((40, 40), (300, 50), (0, 0), (0, 0.5)), words(f"0 of {MANY}", 30, "Left", color=(1, 0.86, 0.5, 1)), parent="Hud")
    yield s.entity("Message", rect((0, -60), (1000, 60), (0.5, 1)), words("", 22), parent="Hud")


def main() -> None:
    s.scene(*garden())
    s.file("Materials/lantern.material", "base_color = 1 0.85 0.6\nroughness = 1\nemissive = 1 0.66 0.3\nemissive_strength = 1.6\n")
    s.file("Materials/firefly.material", "base_color = 0.9 1 0.6\nroughness = 1\nemissive = 0.7 1 0.3\nemissive_strength = 2.5\n")
    s.file("Sounds/catch.wav", d.notes((659.25, 987.77), 0.5, 0.07))
    s.file("Sounds/open.wav", d.notes((392, 493.88, 587.33, 783.99), 1.4, 0.12))
    s.explorer()
    s.font()
    graphs()
    s.project()


if __name__ == "__main__":
    main()
