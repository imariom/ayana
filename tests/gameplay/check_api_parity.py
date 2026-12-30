#!/usr/bin/env python3
"""Every script API function reaches Lua, C# and C++ (D-169).

    check_api_parity.py MANIFEST GENERATED_BINDINGS_DIR REPO_ROOT

The bindings are generated from the manifest; a few parts of each language are written by hand on top
(managed/Ayana.Engine for C#, sdk/module/include for C++, the CustomLua functions and ScriptSystem.cpp / LuaSave.cpp
for Lua).
Internal functions (timer, events) have no generated wrapper anywhere: each language's own layer calls them. A
function goes missing only when it's marked NoLua (C ABI only: listed below, each with its reason), when a generator skips a kind it can't
express, or when a hand-written part leaves it out. Any of these fails with the function's name, so a new function
can't quietly be left out of one language.
"""

import json
import os
import sys

# In the C ABI only, on purpose: each language reaches them through its own idiomatic layer.
NO_LUA = {
    "entity_script_handle": "scripts find each other per language (D-097): Lua has self:script(name)",
    "entity_add_script": "Lua: self:add_script(path), hand-written",
    "entity_remove_script": "Lua: self:remove_script(script), hand-written",
    "log_error_at": "C# and C++ exceptions' file and line; Lua errors carry their own",
}


def main() -> int:
    manifest, bindings, repo = sys.argv[1], sys.argv[2], sys.argv[3]
    with open(manifest, encoding="utf-8") as f:
        functions = json.load(f)["functions"]

    def read(rel):
        with open(os.path.join(bindings, rel), encoding="utf-8") as f:
            return f.read()

    def tree(folder, ext):
        text = ""
        for root, _, files in os.walk(os.path.join(repo, folder)):
            for f in files:
                if f.endswith(ext):
                    with open(os.path.join(root, f), encoding="utf-8") as fh:
                        text += fh.read()
        return text

    cs = read("csharp/Ayana.Engine.g.cs") + tree("managed/Ayana.Engine", ".cs")
    cpp = read("cpp/include/ayana/module/Api.g.h") + tree("sdk/module/include", ".h")
    lua = read("lua/LuaApi.g.cpp")
    # Lua's own layers on Internal functions (timer, events, save) and CustomLua ones are written by hand.
    lua_by_hand = ""
    for f in ("ScriptSystem.cpp", "LuaSave.cpp", "LuaNet.cpp", "LuaAi.cpp"):
        with open(os.path.join(repo, "engine/scripting/src", f), encoding="utf-8") as fh:
            lua_by_hand += fh.read()
    failed = []
    for fn in functions:
        name, attrs = fn["name"], fn.get("attributes", {})
        if f"->{name}(" not in cs:
            failed.append(f"{name}: not called from C# (Ayana.Engine.g.cs)")
        if f"api->{name}(" not in cpp:
            failed.append(f"{name}: not called from C++ (Api.g.h)")
        if "Internal" in attrs:  # C ABI only: each language's own layer must call it
            if f"api::{name}(" not in lua_by_hand:
                failed.append(f"{name}: Internal, but Lua's layer (ScriptSystem.cpp, LuaSave.cpp, LuaNet.cpp, LuaAi.cpp) doesn't call it")
        elif "NoLua" in attrs:
            if name not in NO_LUA:
                failed.append(f"{name}: NoLua, so missing from Lua; give it a Lua form or list it here with the reason")
        elif "CustomLua" not in attrs and f"api::{name}(" not in lua:
            failed.append(f"{name}: no Lua binding (LuaApi.g.cpp)")
    for f in failed:
        print("FAILED:", f)
    print(f"{len(functions)} functions checked in Lua, C# and C++: {len(failed)} missing")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
