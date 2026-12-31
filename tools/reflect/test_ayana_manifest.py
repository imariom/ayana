#!/usr/bin/env python3
"""Tests for ayana_manifest.py (D-053). With --manifest PATH it also checks a built ayana-manifest.json.
Run directly or via ctest (the "manifest" test passes the build's manifest)."""

import json
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ayana_manifest as am  # noqa: E402

BUILT = None  # path from --manifest


def part(module, types=(), enums=(), functions=()):
    return {"module": module, "types": list(types), "enums": list(enums), "functions": list(functions)}


class ResolveTests(unittest.TestCase):
    def setUp(self):
        self.r = am.Resolver({"Shape": {}}, {"ScriptProperty": {}})

    def kind(self, spelling):
        return self.r.resolve(spelling)["kind"]

    def test_scalars_and_math(self):
        for spelling, kind in [("bool", "bool"), ("i32", "int"), ("unsigned int", "uint"), ("usize", "uint"),
                               ("float", "float"), ("double", "double"), ("const std::string&", "string"),
                               ("std::string_view", "string"), ("const char*", "string"), ("math::vec3", "vec3"),
                               ("ayana::math::quat", "quat"), ("Guid", "guid"), ("ecs::Entity", "entity"),
                               ("EntityId", "entity"), ("void", "void"), ("Context&", "context")]:
            self.assertEqual(self.kind(spelling), kind, spelling)

    def test_references_and_containers(self):
        self.assertEqual(self.r.resolve("Shape"), {"spelling": "Shape", "kind": "enum", "ref": "Shape"})
        self.assertEqual(self.r.resolve("physics::Shape")["ref"], "Shape")
        lst = self.r.resolve("std::vector<ScriptProperty>")
        self.assertEqual((lst["kind"], lst["element"]["kind"], lst["element"]["ref"]), ("list", "struct", "ScriptProperty"))
        opt = self.r.resolve("std::optional<std::vector<EntityId>>")
        self.assertEqual((opt["kind"], opt["element"]["kind"], opt["element"]["element"]["kind"]),
                         ("optional", "list", "entity"))
        self.assertEqual(self.kind("std::map<int, int>"), "unknown")

    def test_merge_and_problems(self):
        a = part("a", types=[{"name": "T", "fields": [{"name": "s", "type": "Shape"}, {"name": "w", "type": "Weird"}],
                              "source": "/root/a.h:3"}])
        b = part("b", enums=[{"name": "Shape", "values": [], "source": "/root/b.h:1"}],
                 functions=[{"name": "f", "params": [{"name": "x", "type": "Context&"}], "returns": "Shape",
                             "source": "/root/b.h:9"}])
        m = am.merge([a, b], "/root")
        self.assertEqual(m["format"], "ayana-manifest")
        self.assertEqual(m["types"][0]["fields"][0]["type"]["kind"], "enum")  # resolved across modules
        self.assertEqual(m["types"][0]["source"], "a.h:3")
        self.assertEqual(m["functions"][0]["returns"]["kind"], "enum")
        self.assertEqual(m["types"][0]["module"], "a")
        self.assertEqual(am.problems(m), ["a.h:3: T.w: unknown type 'Weird'"])


@unittest.skipUnless(BUILT or "--manifest" in sys.argv, "needs --manifest PATH")
class BuiltManifestTests(unittest.TestCase):
    """The engine's real manifest: what the bindings and M3-B rely on."""

    @classmethod
    def setUpClass(cls):
        with open(BUILT, encoding="utf-8") as f:
            cls.m = json.load(f)
        cls.types = {t["name"]: t for t in cls.m["types"]}
        cls.functions = {f["name"]: f for f in cls.m["functions"]}

    def test_header_and_modules(self):
        self.assertEqual((self.m["format"], self.m["version"]), ("ayana-manifest", 1))
        for module in ("physics", "render", "scene", "scripting"):
            self.assertIn(module, self.m["modules"])
        self.assertEqual(am.problems(self.m), [])

    def test_components(self):
        t = self.types["Transform"]
        self.assertEqual(t["kind"], "component")
        self.assertEqual({f["name"]: f["type"]["kind"] for f in t["fields"]},
                         {"position": "vec3", "rotation": "quat", "scale": "vec3"})
        self.assertEqual(next(f for f in self.types["EntityInfo"]["fields"] if f["name"] == "layer")["attributes"]["Max"], 15)
        self.assertTrue(self.types["EntityInfo"]["doc"])
        self.assertTrue(self.types["Transform"]["source"].startswith("engine/scene/include/"))

    def test_script_api(self):
        f = self.functions["entity_position"]
        self.assertEqual(f["attributes"], {"Group": "Entity", "Property": "position"})
        self.assertTrue(f["context"])
        self.assertEqual(f["returns"]["kind"], "vec3")
        self.assertEqual(f["doc"], "The position in world space.")
        play = self.functions["entity_play"]
        self.assertEqual([(p["name"], p["type"]["kind"], p["default"]) for p in play["params"]],
                         [("e", "entity", None), ("first", "int", None), ("count", "int", "1"),
                          ("fps", "optional", "std::nullopt")])
        hit = self.functions["physics_raycast"]["returns"]
        self.assertEqual((hit["kind"], hit["element"]["ref"]), ("optional", "RaycastHit"))
        self.assertEqual(self.types["RaycastHit"]["kind"], "struct")
        groups = {f["attributes"].get("Group") for f in self.m["functions"]}
        self.assertEqual(groups, {"Entity", "scene", "input", "lighting", "physics", "game", "audio", "ui", "global", "timer",
                                  "events", "save", "camera", "screen", "tween", "music", "draw", "path", "display", "text", "assets", "texture", "levels", "accessibility", "captions", "analytics", "net", "mods", "senses", "ai", "flow"})
        # Internal (M3-G steps 4 and 8): C ABI only, for each language's own timer / events / save layer.
        internal = sorted(f["name"] for f in self.m["functions"] if f["attributes"].get("Internal"))
        self.assertEqual(internal, ["ai_put", "ai_take", "ai_taken_entity", "events_emit", "events_off", "events_on", "flow_at", "flow_value", "net_put", "net_take", "net_taken_number",
                                    "net_taken_text", "net_taken_vector", "path_find", "path_point", "save_kind",
                                    "save_number", "save_set", "save_text", "save_vector", "timer_cancel",
                                    "timer_frames", "timer_start", "tween_start"])
        undocumented = [f["name"] for f in self.m["functions"]
                        if not f["doc"] and not f["attributes"].get("Setter")]
        self.assertEqual(undocumented, [])  # every getter, method and library function has a doc comment
        # A value that also does something is marked Step, or Flow would do it wherever the value is used (D-425).
        does = {"add", "break", "call", "create", "fill", "finish", "hide", "host", "instantiate", "join", "lay", "paint", "play", "put", "random",
                "remove", "replace", "reverse", "rewind", "rumble", "set", "show", "spawn", "start", "stop", "turn", "unload", "walk"}
        unmarked = [f["name"] for f in self.m["functions"] if f["returns"]["kind"] != "void"
                    and not {"Step", "Internal", "Property"} & set(f["attributes"])
                    and not f["name"].split("_", 1)[-1].startswith(("is_", "has_"))
                    and does & set((f["attributes"].get("Method") or f["attributes"].get("Name") or "").split("_"))]
        self.assertEqual(unmarked, [])


if __name__ == "__main__":
    if "--manifest" in sys.argv:
        i = sys.argv.index("--manifest")
        BUILT = sys.argv[i + 1]
        del sys.argv[i:i + 2]
        BuiltManifestTests.__unittest_skip__ = False
    unittest.main(verbosity=1)
