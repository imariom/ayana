#!/usr/bin/env python3
"""The Fireflies sample (TODO 8.8, D-432), made only with Flow: its files are what tools/samples/gen_fireflies.py writes, and a whole round of it, from the
first firefly to the open gate and the next round, plays the same with its graphs written in Lua, C# and C++.

    test_fireflies.py PLAYER REPO_DIR AYANA_FLOW MANIFEST LANGUAGES
"""

import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gameplay"))
from run_parity import CPP_CMAKE, close, play  # noqa: E402

SPEED = 3.4


def same(a: str, b: str) -> bool:
    if not os.path.exists(b):
        return False
    with open(a, "rb") as fa, open(b, "rb") as fb:
        return fa.read().replace(b"\r\n", b"\n") == fb.read().replace(b"\r\n", b"\n")


def route() -> list:
    """The keys of a walk round the lawn, three times, and out of the gate."""
    keys, now, x, z = [], 0.5, 0.0, 0.0
    places = [p for r in (4.6, 3.2, 4.6) for p in ((r, r), (r, -r), (-r, -r), (-r, r), (0, r))] + [(4.6, -4.6), (0, -4.6), (0, -8.7)]
    for to_x, to_z in places:
        for way, key in ((to_x - x, "d" if to_x > x else "a"), (to_z - z, "s" if to_z > z else "w")):
            if way:
                keys.append(f"{key}@{now:.2f}-{now + abs(way) / SPEED:.2f}")
                now += abs(way) / SPEED + 0.02
        x, z = to_x, to_z
    return keys


def written_in(language: str, sample: str, to: str, flow: str, manifest: str) -> None:
    """The sample with its graphs in another language, as choosing one in the Flow panel leaves it."""
    shutil.copytree(sample, to, ignore=shutil.ignore_patterns("Library"))
    if language == "lua":
        return
    cs = language == "csharp"
    for lua in glob.glob(os.path.join(to, "Assets", "Flow", "*.lua")):
        name = os.path.splitext(os.path.basename(lua))[0]
        out = os.path.join(to, "Assets", "Flow", name.replace(" ", "") + ".cs") if cs else os.path.join(to, "Source", name.replace(" ", "") + ".cpp")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        r = subprocess.run([flow, "--manifest", manifest, os.path.join(to, "Assets", "Flow", name + ".flow"), "--language", language, "--out", out], capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(f"FAILED: {name} in {language}: {r.stdout}{r.stderr}")
        os.remove(lua)
        os.remove(lua + ".meta")
    if not cs:
        with open(os.path.join(to, "Source", "CMakeLists.txt"), "w", encoding="utf-8") as fh:
            fh.write(CPP_CMAKE)
    scene = os.path.join(to, "Assets", "Scenes", "Main.scene")
    with open(scene, encoding="utf-8") as fh:
        text = fh.read()

    def entry(m) -> str:
        values = re.sub(r'name "(\w)', lambda n: 'name "' + n.group(1).upper(), m.group(2)) if cs else m.group(2)
        return f'language {"CSharp" if cs else "Cpp"} path "" className "{m.group(1).replace(" ", "")}" enabled true properties [{values}]'
    text = re.sub(r'language Lua path @\w+ "Flow/([\w ]+)\.lua" className "" enabled true properties \[([^\]]*)\]', entry, text)
    if "language Lua" in text:
        raise SystemExit("FAILED: a script of the scene stayed in Lua")
    with open(scene, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(text)


def main(player: str, repo: str, flow: str, manifest: str, languages: str) -> int:
    sample = os.path.join(repo, "samples", "Fireflies")
    by_hand = [f for ext in ("lua", "cs", "cpp") for f in glob.glob(os.path.join(sample, "**", "*." + ext), recursive=True) if not os.path.exists(os.path.splitext(f)[0] + ".flow")]
    if by_hand:
        raise SystemExit(f"FAILED: not made with Flow: {by_hand}")
    with tempfile.TemporaryDirectory(prefix="ayana-fireflies-") as tmp:
        made = os.path.join(tmp, "made")
        subprocess.run([sys.executable, os.path.join(repo, "tools", "samples", "gen_fireflies.py")], check=True, capture_output=True,
                       env={**os.environ, "AYANA_FIREFLIES_OUT": made, "AYANA_FLOW": flow, "AYANA_MANIFEST": manifest})
        for root, _, files in os.walk(made):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), made)
                if not same(os.path.join(made, rel), os.path.join(sample, rel)):
                    raise SystemExit(f"FAILED: samples/Fireflies/{rel} isn't what gen_fireflies.py writes: run it again")
        first = None
        for language in languages.split(","):
            project = os.path.join(tmp, language)
            written_in(language, sample, project, flow, manifest)
            r = play(player, project, {"seconds": 45, "hold": route(), "watch": ["Player.position", "Gate +1.position", "Lantern 8.scale"]}, language)
            said = [e["message"] for e in r.get("log", []) if re.fullmatch(r"\d+ of 8|Good night", e.get("message", ""))]
            wrong = [e["message"] for e in r.get("log", []) if e.get("level") in ("error", "warning")]
            print(f"{language}: {said} {r.get('watch')}")
            if r["process_exit"] or r.get("errors") or wrong:
                raise SystemExit(f"FAILED: {language}: exit {r['process_exit']}, {wrong}\n{r['stderr'][-2000:]}")
            if said[:9] != [f"{i} of 8" for i in range(1, 9)] + ["Good night"]:
                raise SystemExit(f"FAILED: {language}: the round isn't played to its end")
            if first is None:
                first = (said, r.get("watch"))
            elif said != first[0] or not close(r.get("watch"), first[1]):
                raise SystemExit(f"FAILED: {language} doesn't play as {languages.split(',')[0]} does")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:6]))
