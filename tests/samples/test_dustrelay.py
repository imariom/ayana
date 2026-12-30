#!/usr/bin/env python3
"""The Dust Relay sample (TODO 7.1, D-403): its files are what tools/samples/gen_dustrelay.py writes. Then a server and two players who join it,
as three programs without a window: one fetches the first cell and brings it to the relay, and everyone sees it. Alone, the storm wins.

    test_dustrelay.py PLAYER REPO_DIR
"""

import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time

from check import Check

RULES = "=net.get(scene.find('Game'), '{}', 0)"


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-dustrelay-") as tmp:
        check = Check(player, repo, "DustRelay", tmp)
        check.as_written()
        # Alone first, with the menu's button; it also leaves the explorer's model imported for the others. It's the same game without a network. The clock goes, and so does the air away from the relay.
        air = "=net.get(scene.find('Explorer'), 'air', 0)"
        watched, _ = check.play(9, "--click", "Alone@1", "--hold", "w@1.5-8", watch=[RULES.format("needed"), RULES.format("left"), air, "=net.online()"])
        needed, left, air, online = watched.values()
        if float(needed) != 4 or not 285 < float(left) < 296 or not 80 < float(air) < 100 or online not in (False, "false"):
            check.fail(f"alone: {watched}")
        project = os.path.join(tmp, "DustRelay-1")  # the one that check.play made
        # Where the server is slower than real time (sanitizers), Ben doesn't get as far in his seconds: in this copy he needn't be as close.
        rules = os.path.join(project, "Assets", "Scripts", "game.lua")
        with open(rules, encoding="utf-8") as fh:
            text = fh.read()
        for near, far in (("it.position) < 2.4 then", "it.position) < 9 then"), ("vec(0, 0, 0)) > 7 then", "vec(0, 0, 0)) > 12 then")):
            if text.count(near) != 1:
                check.fail(f"game.lua has no '{near}'")
            text = text.replace(near, far)
        with open(rules, "w", encoding="utf-8") as fh:
            fh.write(text)

        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
            free.bind(("127.0.0.1", 0))
            port = free.getsockname()[1]
        with open(os.path.join(tmp, "server.log"), "w+", encoding="utf-8") as told:
            server = subprocess.Popen([player, "--project", project, "--server", str(port), "--save-dir", os.path.join(tmp, "saves")], stdout=told, stderr=subprocess.STDOUT)

            def log() -> str:
                with open(told.name, encoding="utf-8", errors="replace") as fh:
                    return fh.read()

            def wait(what: str):
                until = time.monotonic() + 60
                while time.monotonic() < until and server.poll() is None:
                    if found := re.search(what, log()):
                        return found
                    time.sleep(0.05)
                check.fail(f"the server never said '{what}'\n{log()[-3000:]}")

            def join(name: str, seconds: float, *holds: str):
                watch = [RULES.format("done"), RULES.format("needed"), "=net.player_count()", "=#scene.find_all('Explorer')", "=tostring(scene.find_all('Explorer')[1].position)"]
                return subprocess.Popen([player, "--project", project, "--join", f"127.0.0.1:{port}", "--name", name, "--save-dir", os.path.join(tmp, name), "--headless", "--max-seconds", str(seconds), "--report", "json",
                                         *(a for h in holds for a in ("--hold", h)), *(a for w in watch for a in ("--watch", w))], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
            try:
                wait("The storm is coming|on port")
                # Ben runs 17 ahead, to the cell itself so that half a second more or less is no matter on a busy computer, and carries it back; Cleo stays at the relay. He's still there when she stops, also when she was slow to start.
                ben = join("Ben", 28, "w@4-8.3", "e@8.6-8.8", "s@9.1-16.4", "e@16.8-17")
                wait("Ben is here")
                cleo = join("Cleo", 19.5)
                seen = {}
                for name, one in (("Ben", ben), ("Cleo", cleo)):
                    out, err = one.communicate(timeout=90)
                    if one.returncode != 0 or " ERROR " in err or " WARN " in err:
                        check.fail(f"{name}: exit {one.returncode}\n{err[-3000:]}\nThe server:\n{log()[-3000:]}")
                    seen[name] = list(json.loads(out)["watch"].values())
                for line in ("Ben took a cell", "Ben brought cell 1 of"):
                    if line not in log():
                        check.fail(f"the server didn't say '{line}'\n{log()[-3000:]}\n{seen}")
                if [float(v) for v in seen["Cleo"][:4]] != [1, 5, 2, 2] or float(seen["Ben"][0]) != 1:
                    check.fail(f"what the players saw at the end: {seen}")
            finally:
                server.terminate()
                server.wait(20)
            if " ERROR " in log() or " WARN " in log():
                check.fail(log()[-3000:])
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
