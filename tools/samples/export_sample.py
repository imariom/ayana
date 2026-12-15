#!/usr/bin/env python3
"""Writes a playable project for one language of a sample written in several (D-192).

    python tools/samples/export_sample.py samples/MeadowDash lua  ~/Ayana Projects/MeadowDash-Lua
    python tools/samples/export_sample.py samples/MeadowDash csharp ~/Ayana Projects/MeadowDash-CSharp
    python tools/samples/export_sample.py samples/MeadowDash cpp  ~/Ayana Projects/MeadowDash-Cpp

The project is the sample's project/ with that language's scripts in it, and its scenes' {{script Name}} and
{{method name}} placeholders filled in: the same project the playtest plays (tests/gameplay/run_parity.py). Open it
in the editor (`ayana-editor --project DIR`) or play it (`ayana-player --project DIR`; C# and C++ need
`--build-scripts` the first time). DIR must not exist yet, or be empty; --replace deletes it first (the tests).
"""

import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), "tests", "gameplay"))

import run_parity  # noqa: E402  (the harness's own project maker, so the export is what the tests play)


def main() -> int:
    args = [a for a in sys.argv[1:] if a != "--replace"]
    if len(args) != 3 or args[1] not in run_parity.LANGUAGES:
        print(__doc__)
        return 2
    sample, language, dest = os.path.abspath(args[0]), args[1], os.path.abspath(args[2])
    if "--replace" in sys.argv[1:]:
        shutil.rmtree(dest, ignore_errors=True)
    if os.path.exists(dest) and os.listdir(dest):
        print(f"{dest} isn't empty: give a new folder")
        return 1
    if os.path.isdir(dest):
        os.rmdir(dest)  # copytree makes it
    with open(os.path.join(sample, "case.json"), encoding="utf-8") as fh:
        script = json.load(fh)["script"]
    run_parity.make_project(sample, language, dest, script)
    print(f"wrote {dest} ({language})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
