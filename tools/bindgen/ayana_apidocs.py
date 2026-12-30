#!/usr/bin/env python3
"""ayana_apidocs: the C# API reference (docs/api/csharp.md) from the reflection manifest (M3 step 16; D-054).

The generated part of the `Ayana` namespace (Entity, the components, Scene, Input, Physics, Game, Audio, Engine)
comes from the same manifest and model as the bindings (ayana_bindgen.py), so the reference matches
Ayana.Engine.g.cs. The hand-written part (Behaviour, [Expose], [Hide], and Entity's script methods) is read from the doc comments in
managed/Ayana.Engine/Behaviour.cs and Scripts.cs beside it.

Usage:
    ayana_apidocs.py --manifest build/<preset>/ayana-manifest.json --behaviour managed/Ayana.Engine/Behaviour.cs
                     --out docs/api/csharp.md          write it
                     --check docs/api/csharp.md        exit 1 if it is out of date (the csharp_api_docs test)
"""

from __future__ import annotations

import argparse
import difflib
import json
import os
import re
import sys
from typing import List

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ayana_bindgen import Model, accessor_fields, cs_public, cs_ret, pascal  # noqa: E402

REGEN = ("python3 tools/bindgen/ayana_apidocs.py --manifest build/macos-debug/ayana-manifest.json "
         "--behaviour managed/Ayana.Engine/Behaviour.cs --out docs/api/csharp.md")


def one_line(doc: str) -> str:
    return " ".join(doc.split()).replace("|", "\\|")


def cs_param(model: Model, p: dict) -> str:
    t = p["type"]
    s = f"{cs_public(model, t)} {p['name']}"
    if t["kind"] == "optional":
        return s + " = null"
    if p["default"] is not None:
        d = p["default"]
        return s + " = " + (d if not t["kind"] == "float" or d.endswith("f") else d + "f")
    return s


def behaviour_members(source: str) -> List[tuple]:
    """(signature, summary) for each documented public member / type in Behaviour.cs."""
    text = open(source, encoding="utf-8").read()
    out = []
    pattern = re.compile(r"((?:[ \t]*///[^\n]*\n)+)(?:[ \t]*\[[^\n]*\]\n)*[ \t]*(public [^\n{;=]*)")
    for doc, decl in pattern.findall(text):
        summary = " ".join(line.strip()[3:].strip() for line in doc.strip().splitlines())
        summary = re.sub(r"</?summary>", "", summary).strip()
        decl = re.sub(r"\s+", " ", decl).strip()
        decl = re.sub(r"^public (abstract |virtual |sealed |static )*", "", decl).strip()
        out.append((decl, summary))
    return out


# Groups whose C# class is hand-written (their functions are NoCSharp in Api.h): the class's name, the
# methods named differently from the script name, and a note on what else the class has.
CS_HANDWRITTEN = {
    "ui": ("UI", {"text": "GetText"},
           "Hand-written in `managed/Ayana.Engine/UI.cs`; each method calls the engine function of the same name. "
           "`UI.Text(name)`, `Image`, `Button`, `ProgressBar`, `Slider`, `Toggle` and `TextInput` return the "
           "element's component, or `null`."),
    "save": ("Save", {},
             "Plus two hand-written in `managed/Ayana.Engine/Save.cs` (M3-G step 8): `Set(string key, Value value)` "
             "saves a bool, number, string or `Vector3` (`Value.Nil` removes the key; an `Entity` throws), and "
             "`Get(string key, Value fallback = default)` returns it, or `fallback`. A shipped game saves per user "
             "(`%APPDATA%`, `~/Library/Application Support`, `~/.local/share`); the editor's Play mode and headless "
             "playtests save in `<project>/Library/SaveData` (Run > Clear Save Data empties it)."),
    "net": ("Net", {},
            "Plus seven hand-written in `managed/Ayana.Engine/Net.cs` (D-401), for any `Value`: `Set(Entity entity, string name, Value value)` and "
            "`Get(Entity entity, string name, Value fallback = default)`, a shared value of an object with a Network Object; `Send(string name, "
            "Value value = default)` to the host, `SendTo(int player, string name, Value value = default)` and `SendAll(string name, Value value = "
            "default)`, heard with `Events.On(\"net:\" + name, ...)`; and `SetInput(string name, Value value)` and `Input(Entity entity, string "
            "name, Value fallback = default)`, more of a player's input than keys and actions. docs/SCRIPTING.md, Multiplayer."),
    "ai": ("Ai", {},
           "Plus two hand-written in `managed/Ayana.Engine/Ai.cs` (D-411), for any `Value`: `Set(Entity entity, string name, Value value)` and "
           "`Get(Entity entity, string name)`, one of the values of the object's Behavior Tree. docs/SCRIPTING.md, Behavior trees."),
    "tween": ("Tween", {},
              "Plus `To`, hand-written in `managed/Ayana.Engine/Tween.cs` (M3-G step 12): "
              "`To(Entity target, string field, float value, double seconds, string ease = \"linear\", double delay = 0, "
              "int plays = 1, bool yoyo = false, Action? onDone = null)` and the same with a `Vector3 value`. `field` is "
              "\"position\", \"rotation\" (degrees), \"scale\", each with \".x\" / \".y\" / \".z\", or a component's number "
              "or vector field (\"SpriteRenderer.color.a\"). It returns a `TweenHandle` (`Stop()`, `Finish()`, `Running`); "
              "`Stop`, `Finish` and `Running` below take its id. A tween belongs to the script that starts it."),
}


# Written by hand in managed/Ayana.Engine/Callbacks.cs on the Internal timer_* and events_* functions (M3-G step 4,
# D-176): (class, about, [(signature, returns, description)]).
CS_CALLBACK_CLASSES = [
    ("Timers", "Timers on game time: they slow with `Game.SetTimeScale` and stop while paused. A timer belongs to the "
               "script that starts it and ends with it. `Timers`, not `Timer`: game projects import System.Threading, "
               "which has a Timer of its own.",
     [("After(double seconds, Action fn)", "TimerHandle",
       "Calls `fn` once, `seconds` of game time from now (0: at the start of the next frame)."),
      ("Every(double seconds, Action fn)", "TimerHandle",
       "Calls `fn` every `seconds` of game time, at most once a frame, until cancelled."),
      ("Frames(int frames, Action fn)", "TimerHandle",
       "Calls `fn` at the start of the update `frames` frames from now (1: the next), whatever the time scale."),
      ("Cancel(TimerHandle timer)", "bool", "Stops a timer (or `timer.Cancel()`). True if it was still waiting.")]),
    ("Wait", "Waiting in `async` methods, on the game loop: `await Wait.Seconds(1.5);`. The code after it continues on "
             "the game's thread at the start of an update, in the same order as Lua's `run()` and `wait()`; what is "
             "still waiting when its script goes never continues.",
     [("Seconds(double seconds)", "WaitFor", "Waits `seconds` of game time (0: until the next frame)."),
      ("Frames(int frames)", "WaitFor", "Waits `frames` updates, whatever the time scale."),
      ("Until(Func<bool> condition)", "WaitFor",
       "Waits until `condition()` is true, checking at the start of each update; not at all if it already is.")]),
    ("Events", "Events by name, between scripts of every language. A `Value` is nothing, a bool, a number, a string, "
               "a `Vector3` or an `Entity` (`value.Type`, `IsNil`, `AsBool`, `AsNumber`, `AsString`, `AsVector`, "
               "`AsEntity`). A handler belongs to the script that adds it and ends with it.",
     [("On(string name, Action<Value> fn)", "EventSubscription",
       "Calls `fn(value)` whenever `name` is emitted, until `Off`. Also `On(name, Action fn)`."),
      ("Off(EventSubscription handler)", "bool", "Stops a handler (or `handler.Off()`). True if it was still on."),
      ("Emit(string name, Value value = default)", "int",
       "Calls every handler of `name` now, in the order they were added; returns how many ran. `value` converts "
       "from bool, double, float, int, string, Vector3 and Entity.")]),
    ("Pool", "Objects reused instead of made and destroyed (bullets, coins, effects), in "
             "`managed/Ayana.Engine/Pool.cs` (M3-G step 7): `new Pool(\"Prefabs/Bullet.prefab\")` or "
             "`new Pool(templateEntity)`. A released object is switched off; `Get` switches it back on, so its "
             "scripts' `OnEnable` runs again at the next frame, not `OnStart`.",
     [("Get(Vector3? at = null)", "Entity?", "A released object switched back on (moved to `at`), else a new one."),
      ("Release(Entity e)", "void", "Switches the object off and keeps it for the next `Get`."),
      ("Available", "int", "How many released objects wait for `Get` (a property).")]),
    ("Pathfinding", "A* across a Tilemap, around the tiles of its collision layers, in "
                    "`managed/Ayana.Engine/Pathfinding.cs` (M3-G step 17). `Pathfinding`, not `Path`: game projects "
                    "import System.IO. Objects can also walk a path themselves: `entity.WalkTo(map, target, speed)`, "
                    "`Walking()`, `StopWalking()`.",
     [("Find(Entity map, Vector3 from, Vector3 to, bool diagonal = true)", "Vector3[]?",
       "The cells' middles from the one after `from`'s to `to`'s, or null when there's no way. `diagonal`: corners "
       "too, never squeezing between two solid cells.")]),
]


def cs_class(g: str) -> str:
    if g in CS_HANDWRITTEN:
        return CS_HANDWRITTEN[g][0]
    return "Engine" if g == "global" else pascal(g)


def generate(model: Model, behaviour_source: str) -> str:
    L = ["# C# API reference (`Ayana` namespace)", "",
         "<!-- Generated by tools/bindgen/ayana_apidocs.py from the reflection manifest and Behaviour.cs. Do not edit:",
         f"     {REGEN} -->", "",
         "Everything a C# gameplay script can call. Scripts are classes deriving from `Behaviour` (see",
         "[SCRIPTING.md](../SCRIPTING.md#c-scripts-m3) for the guide). The engine API below is generated from the same",
         "reflection manifest as the Lua and C++ APIs (D-054), so the names and behaviour match: Lua's",
         "`self:position()` is C#'s `Entity.Position`, Lua's `scene.find(name)` is `Scene.Find(name)`.", "",
         "An engine error (a missing component, a destroyed object) throws `ScriptException`. Vectors are",
         "`System.Numerics.Vector2` / `Vector3`.", "",
         "## Contents", "",
         "* [Behaviour](#behaviour) and the [attributes](#attributes)",
         "* [Entity](#entity): [properties](#entity-properties), [methods](#entity-methods), "
         "[components](#entity-components)"]
    groups = [g for g in model.groups() if g != "Entity" and model.wrapped(g)]
    libs = [(cs_class(g), g) for g in groups]
    L.append("* Static classes: " + ", ".join(f"[{c}](#{c.lower()})" for c, _ in libs) + ", "
             + ", ".join(f"[{c}](#{c.lower()})" for c, _, _ in CS_CALLBACK_CLASSES))
    L.append("* [Components](#components): " + ", ".join(f"[{t['name']}](#{t['name'].lower()})" for t in model.components()))
    if model.structs_used():
        L.append("* [Structs and enums](#structs-and-enums)")
    L.append("")

    # Behaviour (hand-written)
    members = behaviour_members(behaviour_source)
    L += ["## Behaviour", "", "`public abstract class Behaviour`", ""]
    cls = [m for m in members if m[0].startswith("class Behaviour")]
    if cls:
        L += [cls[0][1], ""]
    L += ["| Member | Description |", "|---|---|"]
    for decl, summary in members:
        if decl.startswith("class "):
            continue
        L.append(f"| `{decl}` | {one_line(summary)} |")
    L += ["", "### Attributes", "", "| Attribute | Description |", "|---|---|"]
    for decl, summary in members:
        if decl.startswith("class ") and "Attribute" in decl:
            name = decl.split()[1].replace("Attribute", "")
            L.append(f"| `[{name}]` | {one_line(summary)} |")
    L.append("")

    # Entity
    L += ["## Entity", "", "`public readonly struct Entity`: an object in the scene. `Entity.None` is no object;",
          "`IsNone` tells. Equality compares the object, not its values.", "",
          "### Entity properties", "", "| Property | Type | Access | Description |", "|---|---|---|---|"]
    for name, (getter, setter) in model.properties().items():
        if not getter:
            continue
        L.append(f"| `{pascal(name)}` | `{cs_public(model, getter['returns'])}` | {'get, set' if setter else 'get'} | "
                 f"{one_line(getter['doc'])} |")
    L += ["", "### Entity methods", "", "| Method | Returns | Description |", "|---|---|---|"]
    for f in model.methods():
        sig = ", ".join(cs_param(model, p) for p in f["params"][1:])
        L.append(f"| `{pascal(model.script_name(f))}({sig})` | `{cs_ret(model, f)}` | {one_line(f['doc'])} |")
    # Hand-written next to Behaviour.cs: finding, adding and removing scripts (D-097).
    scripts = os.path.join(os.path.dirname(behaviour_source), "Scripts.cs")
    L += ["", "### Entity scripts", "",
          "C# scripts finding each other ([guide](../SCRIPTING.md#scripts-finding-each-other)).", "",
          "| Method | Description |", "|---|---|"]
    for decl, summary in behaviour_members(scripts):
        if "Entity" not in decl.split("(")[0].split():  # not the struct itself
            L.append(f"| `{decl}` | {one_line(summary)} |")
    L += ["", "### Entity components", "",
          "Each component is a property of the same name, `null` when the object has none:",
          "`if (Entity.SpriteRenderer is SpriteRenderer s) s.Fps = 12;`", ""]
    L.append(", ".join(f"`{t['name']}?`" for t in model.components()))
    L.append("")

    # Libraries
    for cls_name, g in libs:
        L += [f"## {cls_name}", "", f"`public static class {cls_name}`", ""]
        renames = CS_HANDWRITTEN[g][1] if g in CS_HANDWRITTEN else {}
        if g in CS_HANDWRITTEN:
            L += [CS_HANDWRITTEN[g][2], ""]
        L += ["| Method | Returns | Description |", "|---|---|---|"]
        for f in model.wrapped(g):
            sig = ", ".join(cs_param(model, p) for p in f["params"])
            name = renames.get(model.script_name(f), pascal(model.script_name(f)))
            L.append(f"| `{name}({sig})` | `{cs_ret(model, f)}` | {one_line(f['doc'])} |")
        L.append("")

    # Timer and Events: hand-written on the Internal timer_* / events_* functions.
    for cls_name, about, rows in CS_CALLBACK_CLASSES:
        L += [f"## {cls_name}", "", f"`public static class {cls_name}`", "", about, "",
              "| Method | Returns | Description |", "|---|---|---|"]
        L += [f"| `{sig}` | `{ret}` | {doc} |" for sig, ret, doc in rows]
        L.append("")

    # Components
    L += ["## Components", "",
          "`public readonly struct <Name>`: a view of one object's component; every property reads or writes the",
          "engine directly. Get one from `Entity.<Name>`.", ""]
    for t in model.components():
        L += [f"### {t['name']}", ""]
        if t["doc"]:
            L += [one_line(t["doc"]), ""]
        fields = accessor_fields(model, t)
        if not fields:
            L += ["No fields scripts can reach.", ""]
            continue
        L += ["| Property | Type | Access | Description |", "|---|---|---|---|"]
        for fl in fields:
            access = "get" if fl["attributes"].get("ReadOnly") else "get, set"
            L.append(f"| `{pascal(fl['name'])}` | `{cs_public(model, fl['type'])}` | {access} | {one_line(fl['doc'])} |")
        L.append("")

    # Structs and enums
    enums = sorted({f["type"]["ref"] for t in model.components() for f in accessor_fields(model, t)
                    if f["type"]["kind"] == "enum"})
    if model.structs_used() or enums:
        L += ["## Structs and enums", ""]
        for s in model.structs_used():
            L += [f"### {s['name']}", ""]
            if s["doc"]:
                L += [one_line(s["doc"]), ""]
            L += ["| Field | Type | Description |", "|---|---|---|"]
            for fl in s["fields"]:
                L.append(f"| `{pascal(fl['name'])}` | `{cs_public(model, fl['type'])}` | {one_line(fl['doc'])} |")
            L.append("")
        for e in enums:
            en = model.enums[e]
            L += [f"### {e}", ""]
            if en["doc"]:
                L += [one_line(en["doc"]), ""]
            L += ["`" + "`, `".join(v["name"] for v in en["values"]) + "`", ""]
    return "\n".join(L).rstrip() + "\n"


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--manifest", required=True)
    ap.add_argument("--behaviour", required=True)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--out")
    g.add_argument("--check")
    args = ap.parse_args(argv)
    with open(args.manifest, encoding="utf-8") as f:
        text = generate(Model(json.load(f)), args.behaviour)
    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        return 0
    with open(args.check, encoding="utf-8") as f:
        current = f.read()
    if current == text:
        return 0
    sys.stdout.writelines(difflib.unified_diff(current.splitlines(True), text.splitlines(True), args.check, "generated"))
    print(f"\n{args.check} is out of date. Regenerate it:\n  {REGEN}")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
