#!/usr/bin/env python3
"""ayana_manifest: merges the per-module reflection JSON into one manifest (M3-B readiness item a; D-053).

ayana_reflect.py --out-json writes each module's types, enums and functions with their C++ types as written.
This step puts the modules together and resolves every type spelling to a kind, now that every reflected
enum and struct is known:

    {"spelling": "std::vector<ScriptProperty>", "kind": "list",
     "element": {"spelling": "ScriptProperty", "kind": "struct", "ref": "ScriptProperty"}}

Kinds: void, bool, int, uint, float, double, string, vec2, vec3, vec4, quat, guid, entity, enum, struct,
list (element), optional (element), context (the script API's Context), unknown. A field of an unknown kind is
an error with --strict (the bindings couldn't represent it).

The manifest is the one machine-readable description of the engine API. The binding generator (C#, Lua, C++
module headers, Luau type definitions) reads it, and so will M3-B's AI tools, language-server stubs and Flow
nodes. It's regenerated at every build (and, for game code, at hot reload).

Usage:
    ayana_manifest.py --out ayana-manifest.json [--root DIR] [--strict] MODULE.json...
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from typing import Dict, List, Optional

FORMAT = "ayana-manifest"
VERSION = 1

_SCALARS = {
    "void": "void", "bool": "bool",
    "int": "int", "short": "int", "long": "int", "long long": "int", "i8": "int", "i16": "int", "i32": "int",
    "i64": "int", "int8_t": "int", "int16_t": "int", "int32_t": "int", "int64_t": "int",
    "unsigned": "uint", "unsigned int": "uint", "u8": "uint", "u16": "uint", "u32": "uint", "u64": "uint",
    "usize": "uint", "size_t": "uint", "uint8_t": "uint", "uint16_t": "uint", "uint32_t": "uint",
    "uint64_t": "uint",
    "float": "float", "f32": "float", "double": "double", "f64": "double",
    "std::string": "string", "std::string_view": "string", "const char*": "string", "char const*": "string",
    "vec2": "vec2", "vec3": "vec3", "vec4": "vec4", "quat": "quat",
    "Guid": "guid", "Entity": "entity", "EntityId": "entity",
}


def strip_qualifiers(spelling: str) -> str:
    s = spelling.strip()
    if s in ("const char*", "char const*"):
        return "const char*"
    s = re.sub(r"\bconst\b|\bvolatile\b", "", s)
    s = s.replace("&", "").strip()
    return re.sub(r"\s+", " ", s)


def leaf(name: str) -> str:
    """'ayana::math::vec3' -> 'vec3' (outside template arguments)."""
    return name.split("::")[-1]


def template_arg(s: str, template: str) -> Optional[str]:
    m = re.fullmatch(rf"(?:std::)?{template}<(.*)>", s)
    return m.group(1).strip() if m else None


class Resolver:
    def __init__(self, enums: Dict[str, dict], structs: Dict[str, dict]):
        self.enums = enums
        self.structs = structs

    def resolve(self, spelling: str) -> dict:
        s = strip_qualifiers(spelling)
        out = {"spelling": spelling}
        for tpl, kind in (("vector", "list"), ("optional", "optional")):
            arg = template_arg(s, tpl)
            if arg is not None:
                out["kind"] = kind
                out["element"] = self.resolve(arg)
                return out
        if s in _SCALARS:
            out["kind"] = _SCALARS[s]
            return out
        name = leaf(s)
        if name == "Context":
            out["kind"] = "context"
        elif name in _SCALARS and s.startswith(("std::", "math::", "ayana::", "ecs::", "scene::")):
            out["kind"] = _SCALARS[name]
        elif name in self.enums:
            out["kind"] = "enum"
            out["ref"] = name
        elif name in self.structs:
            out["kind"] = "struct"
            out["ref"] = name
        else:
            out["kind"] = "unknown"
        return out


def relative(source: str, root: Optional[str]) -> str:
    path, _, line = source.rpartition(":")
    if root:
        try:
            path = os.path.relpath(path, root).replace("\\", "/")
        except ValueError:
            pass
    return f"{path}:{line}"


def unknown_kinds(t: dict) -> List[dict]:
    if t["kind"] == "unknown":
        return [t]
    return unknown_kinds(t["element"]) if "element" in t else []


def merge(parts: List[dict], root: Optional[str]) -> dict:
    enums: Dict[str, dict] = {}
    structs: Dict[str, dict] = {}
    for p in parts:
        for e in p["enums"]:
            enums[e["name"]] = e
        for t in p["types"]:
            structs[t["name"]] = t
    r = Resolver(enums, structs)
    out = {"format": FORMAT, "version": VERSION, "modules": [p["module"] for p in parts],
           "enums": [], "types": [], "functions": []}
    for p in parts:
        for e in p["enums"]:
            out["enums"].append({**e, "module": p["module"], "source": relative(e["source"], root)})
        for t in p["types"]:
            fields = [{**f, "type": r.resolve(f["type"])} for f in t["fields"]]
            out["types"].append({**t, "module": p["module"], "fields": fields, "source": relative(t["source"], root)})
        for fn in p["functions"]:
            params = [{**a, "type": r.resolve(a["type"])} for a in fn["params"]]
            out["functions"].append({**fn, "module": p["module"], "returns": r.resolve(fn["returns"]),
                                     "params": params, "source": relative(fn["source"], root)})
    for key in ("enums", "types", "functions"):
        out[key].sort(key=lambda item: item["name"])
    return out


def problems(manifest: dict) -> List[str]:
    found = []
    for t in manifest["types"]:
        for f in t["fields"]:
            for u in unknown_kinds(f["type"]):
                found.append(f"{t['source']}: {t['name']}.{f['name']}: unknown type '{u['spelling']}'")
    for fn in manifest["functions"]:
        for a in fn["params"]:
            for u in unknown_kinds(a["type"]):
                found.append(f"{fn['source']}: {fn['name']}({a['name']}): unknown type '{u['spelling']}'")
        for u in unknown_kinds(fn["returns"]):
            found.append(f"{fn['source']}: {fn['name']} returns unknown type '{u['spelling']}'")
    return found


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", required=True)
    ap.add_argument("--root", help="make source paths relative to this folder")
    ap.add_argument("--strict", action="store_true", help="fail on types the bindings can't represent")
    ap.add_argument("parts", nargs="+")
    args = ap.parse_args(argv)
    parts = []
    for path in args.parts:
        with open(path, encoding="utf-8") as f:
            parts.append(json.load(f))
    parts.sort(key=lambda p: p["module"])
    manifest = merge(parts, args.root)
    issues = problems(manifest)
    for issue in issues:
        print(f"{'error' if args.strict else 'warning'}: {issue}", file=sys.stderr)
    if issues and args.strict:
        return 1
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    text = json.dumps(manifest, indent=1) + "\n"
    # Unchanged output keeps its timestamp, so nothing downstream rebuilds.
    if os.path.exists(args.out):
        with open(args.out, encoding="utf-8") as f:
            if f.read() == text:
                return 0
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
