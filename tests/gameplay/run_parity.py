#!/usr/bin/env python3
"""M3-G's parity test (D-169): the same game logic in Lua, C# and C++ must play the same.

    run_parity.py PLAYER CASE_DIR [--languages lua,csharp,cpp]

A case is a folder:

    case.json         seconds, seed, hold, click, mouse, wheel, watch (ayana-player --headless options), "script": the
                      behaviour's name ("Driver"), and optionally "expect": report fields every run must have
                      ({"exit": "quit", "frames": 40}), "prefix": the log lines compared (default "parity: "), and
                      "languages": the ones this case has so far (a sample game written a language at a time), and
                      "server": true to run a server of it too, that the player joins (D-401)
    project/          the project; its scenes and prefabs may hold "{{script Name}}" lines, replaced by each
                      language's entry, and "{{method snake_name}}", replaced by the method's name as that language
                      writes it (snake_name, SnakeName, snakeName: a UI button's On Click, D-192)
    lua/Name.lua      the same logic three times
    csharp/Name.cs
    cpp/Name.cpp      (and any .h they share)
    flow/Name.flow    (none: a graph with every node there is) or one graph (D-426), which ayana-flow writes in each language: --flow AYANA_FLOW MANIFEST

Each language gets a copy of the project with its script, is built (--build-scripts) and played headless with the
same input. The runs must have no errors, the same "parity: ..." lines in the same order, the same watched values
(numbers to 1e-4), and end the same way (exit, frames, restarts). With --languages, a step can run the languages it has so far; CI runs all three.
"""

import contextlib
import hashlib
import json
import math
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

LANGUAGES = {
    "lua": ("Lua", "Assets/Scripts/{name}.lua", ".lua"),
    "csharp": ("CSharp", "Assets/Scripts/{name}.cs", ".cs"),
    "cpp": ("Cpp", "Source/{name}.cpp", ".cpp"),
}

CPP_CMAKE = """cmake_minimum_required(VERSION 3.28)
project(Game CXX)
find_package(AyanaModule REQUIRED)
ayana_add_module(Game)
"""



@contextlib.contextmanager
def scratch_dir(prefix):
    """TemporaryDirectory(ignore_cleanup_errors=True) for Python 3.9, the minimum the build asks for."""
    path = tempfile.mkdtemp(prefix=prefix)
    try:
        yield path
    finally:
        shutil.rmtree(path, ignore_errors=True)

def entry(language: str, name: str) -> str:
    """The Scripts entry a scene holds for this language's script (id: stable, from the name)."""
    kind, path, _ = LANGUAGES[language]
    guid = hashlib.md5(f"parity/{name}".encode()).hexdigest()
    lua_path = f'"Scripts/{name}.lua"' if language == "lua" else '""'
    class_name = '""' if language == "lua" else f'"{name}"'
    return (f"      {{\n        id {guid}\n        language {kind}\n        path {lua_path}\n"
            f"        className {class_name}\n        enabled true\n        properties []\n      }}")


def method_name(language: str, snake: str) -> str:
    """A method's name as each language writes it: Lua new_game, C# NewGame, C++ newGame."""
    if language == "lua":
        return snake
    words = snake.split("_")
    pascal = "".join(w[:1].upper() + w[1:] for w in words)
    return pascal if language == "csharp" else pascal[:1].lower() + pascal[1:]


def make_project(case: str, language: str, dest: str, script: str) -> None:
    shutil.copytree(os.path.join(case, "project"), dest, ignore=shutil.ignore_patterns("Library"))
    for root, _, files in os.walk(os.path.join(dest, "Assets")):
        for f in files:
            if not f.endswith((".scene", ".prefab")):
                continue
            p = os.path.join(root, f)
            with open(p, encoding="utf-8") as fh:
                text = fh.read()
            if "{{script " not in text and "{{method " not in text:
                continue
            text = re.sub(r"\{\{method (\w+)\}\}", lambda m: method_name(language, m.group(1)), text)
            out = []
            for line in text.splitlines():
                s = line.strip()
                out.append(entry(language, s[len("{{script "):-2]) if s.startswith("{{script ") and s.endswith("}}") else line)
            with open(p, "w", encoding="utf-8", newline="\n") as fh:
                fh.write("\n".join(out) + "\n")
    _, path, ext = LANGUAGES[language]
    src_dir = os.path.join(case, language)
    if os.path.isdir(os.path.join(case, "flow")):
        src_dir = os.path.join(dest, "FlowScripts")
        os.makedirs(src_dir)
        write_graphs(os.path.join(case, "flow"), language, src_dir, ext, script)
    for f in os.listdir(src_dir):
        if language == "cpp" and f.endswith(".h"):  # a header the .cpp files share, next to them in Source/
            target = os.path.join(dest, "Source", f)
        elif not f.endswith(ext):
            continue
        else:
            target = os.path.join(dest, path.format(name=os.path.splitext(f)[0]))
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(os.path.join(src_dir, f), target)
    if language == "cpp":
        with open(os.path.join(dest, "Source", "CMakeLists.txt"), "w", encoding="utf-8") as fh:
            fh.write(CPP_CMAKE)
    if not os.path.exists(os.path.join(src_dir, script + ext)):
        raise SystemExit(f"{case}: {language}/{script}{ext} is missing")


def write_graphs(folder: str, language: str, into: str, ext: str, script: str) -> None:
    if "--flow" not in sys.argv:
        raise SystemExit("this case is a Flow graph: --flow AYANA_FLOW MANIFEST")
    tool, manifest = sys.argv[sys.argv.index("--flow") + 1:][:2]
    graphs = sorted(f for f in os.listdir(folder) if f.endswith(".flow"))
    def own_node(f: str) -> bool:  # it's part of the graphs that use it (D-430), and no script itself
        with open(os.path.join(folder, f), encoding="utf-8") as fh:
            return re.search(r"^node \d+ node_(start|input|output) ", fh.read(), re.M) is not None
    graphs = [f for f in graphs if not own_node(f)]
    for f in graphs or [script]:
        out = os.path.join(into, os.path.splitext(f)[0] + ext)
        graph = os.path.join(folder, f) if graphs else "--every-node"
        watched = ["--watched"] if "--watched" in sys.argv else []  # the copies that run while a graph is watched do the same (D-429)
        run([tool, "--manifest", manifest, graph, "--language", language, "--out", out, *watched], f"{f} as {language}")
        checker = os.path.join(os.path.dirname(tool), "ayana-luau-check" + os.path.splitext(tool)[1])
        if language == "lua" and not watched and os.path.exists(checker):  # what isn't run is looked at too
            types = os.path.join(os.path.dirname(manifest), "generated/bindings/luau/ayana.d.luau")
            run([checker, "--definitions", types, out], f"{f} as Lua")


def run(command: list, what: str) -> None:
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{what}: {r.stdout}{r.stderr}")


class Server:
    """The same game as a server in a process of its own, for the player to join (D-401)."""

    def __init__(self, player: str, project: str, options: dict, language: str):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.report, self.log = project + "-server.json", project + "-server.log"
        cmd = [player, "--server", str(self.port), "--project", project, "--max-seconds", str(options.get("seconds", 2) + 10),
               "--password", "parity", "--report-file", self.report, "--save-dir", project + "-server-saves"]
        if language != "lua":
            cmd += ["--build-scripts"]
        if language == "csharp":
            cmd += ["--csharp", "jit"]
        with open(self.log, "w", encoding="utf-8") as fh:
            self.process = subprocess.Popen(cmd, stdout=fh, stderr=subprocess.STDOUT)
        end = time.time() + 600
        while "Hosting a multiplayer game on port" not in self.text():
            if self.process.poll() is not None or time.time() > end:
                self.process.kill()
                raise SystemExit(f"{language}: the server didn't start:\n{self.text()[-3000:]}")
            time.sleep(0.05)

    def text(self) -> str:
        with open(self.log, encoding="utf-8", errors="replace") as fh:
            return fh.read()

    def finish(self) -> dict:
        try:
            code = self.process.wait(60)
        except subprocess.TimeoutExpired:
            self.process.kill()
            raise SystemExit(f"the server didn't end:\n{self.text()[-3000:]}")
        with open(self.report, encoding="utf-8") as fh:
            report = json.load(fh)
        report["process_exit"], report["stderr"] = code, self.text()
        return report


def play(player: str, project: str, options: dict, language: str, port: int = 0) -> dict:
    cmd = [player, "--headless", "--project", project, "--max-seconds", str(options.get("seconds", 2)),
           "--seed", str(options.get("seed", 0)), "--report", "json"]
    if port:
        cmd += ["--join", f"127.0.0.1:{port}", "--name", "Ann", "--password", "parity"]
    if language != "lua" and not port:  # the server has built it
        cmd += ["--build-scripts"]
    if language == "csharp":
        cmd += ["--csharp", "jit"]
    for key in ("hold", "click", "watch", "mouse", "wheel"):
        for v in options.get(key, []):
            cmd += [f"--{key}", v]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    try:
        report = json.loads(r.stdout)
    except json.JSONDecodeError:
        print(r.stdout[-3000:], r.stderr[-3000:])
        raise SystemExit(f"{language}: no report (exit {r.returncode})")
    report["process_exit"] = r.returncode
    report["stderr"] = r.stderr
    return report


PREFIX = "parity: "


def parity_lines(report: dict) -> list:
    return [e["message"] for e in report.get("log", []) if e.get("message", "").startswith(PREFIX)]


def close(a, b) -> bool:
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool):
        return math.isclose(a, b, rel_tol=1e-4, abs_tol=1e-4)
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(close(x, y) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(close(a[k], b[k]) for k in a)
    return a == b


def main() -> int:
    player, case = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    languages = list(LANGUAGES)
    if "--languages" in sys.argv:
        languages = sys.argv[sys.argv.index("--languages") + 1].split(",")
    with open(os.path.join(case, "case.json"), encoding="utf-8") as fh:
        options = json.load(fh)
    script = options["script"]
    global PREFIX
    PREFIX = options.get("prefix", PREFIX)
    if "languages" in options:  # a case written a language at a time runs the ones it has
        languages = [l for l in languages if l in options["languages"]]
    name = os.path.basename(case)
    runs, servers = {}, {}
    with scratch_dir(f"ayana-parity-{name}-") as tmp:
        for language in languages:
            project = os.path.join(tmp, language)
            make_project(case, language, project, script)
            if options.get("server"):
                server = Server(player, project, options, language)
                try:
                    runs[language] = play(player, project, options, language, server.port)
                    servers[language] = server.finish()
                finally:
                    server.process.kill()  # nothing if it has ended
            else:
                runs[language] = play(player, project, options, language)

    failed = []
    for language, r in [(f"{l} server", r) for l, r in servers.items()] + list(runs.items()):
        lines = parity_lines(r)
        print(f"--- {language}: exit {r['process_exit']} ({r.get('exit')} after {r.get('frames')} frames), "
              f"{r.get('errors')} errors, {len(lines)} parity lines")
        for line in lines:
            print("   ", line)
        print("    watch:", json.dumps(r.get("watch", {})))
        if r["process_exit"] != 0 or r.get("errors", 0) != 0:
            failed.append(f"{language} ran with errors")
            for e in r.get("log", []):
                if e.get("level") in ("error", "warning"):
                    print("    !", e.get("message"))
            print(r["stderr"][-2000:])
        if not lines:
            failed.append(f"{language} printed no '{PREFIX}' lines (did its script run?)")
        for expr, value in r.get("watch", {}).items():  # {"error": ...}: a typo, or "=" missing before Lua
            if isinstance(value, dict) and "error" in value:
                failed.append(f"{language}: --watch {expr}: {value['error']}")
    first = languages[0]
    for language in languages[1:]:
        if parity_lines(runs[language]) != parity_lines(runs[first]):
            failed.append(f"{language}'s parity lines differ from {first}'s")
        if not close(runs[language].get("watch", {}), runs[first].get("watch", {})):
            failed.append(f"{language}'s watched values differ from {first}'s")
        if servers and parity_lines(servers[language]) != parity_lines(servers[first]):
            failed.append(f"{language}'s server's parity lines differ from {first}'s")
        for key in ("exit", "restarts") if servers else ("exit", "frames", "restarts"):  # how the run ended: game.quit(), a restart
            if runs[language].get(key) != runs[first].get(key):
                failed.append(f"{language}'s {key} ({runs[language].get(key)}) differs from {first}'s "
                              f"({runs[first].get(key)})")
    for key, want in options.get("expect", {}).items():  # report fields every run must have ("exit": "quit")
        for language in languages:
            if runs[language].get(key) != want:
                failed.append(f"{language}: {key} is {runs[language].get(key)!r}, expected {want!r}")
    for f in failed:
        print("FAILED:", f)
    if not failed:
        print(f"parity '{name}': {', '.join(languages)} play the same")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
