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

# What the players do in the copy: once Cleo is there too, Ben fetches the cell at (0, 24) and brings it to the relay. He asks again every two seconds until he sees that it was done.
BEN = """
local pressed, clock, over = false, 0, 0
function used(self)
    local before = pressed
    pressed = net.input(self, "use", 0) > 0
    return pressed and not before
end
local function play(self, dt)
    clock += dt
    if net.get(scene.find("Game"), "done", 0) > 0 then
        over += dt
        net.set_input("go", 0)
        if over > (if net.player_name(net.owner(self)) == "Ben" then 8 else 1) then game.quit() end -- Ben is still there when Cleo leaves
    elseif net.player_name(net.owner(self)) == "Ben" and net.player_count() == 2 then
        local carrying = net.get(self, "carrying", false)
        local left = (if carrying then 3 else 24) - self.position.z
        net.set_input("go", if math.abs(left) > 0.8 then math.sign(left) else 0)
        net.set_input("use", if math.abs(left) < 1.2 and clock % 2 < 1 then 1 else 0)
    end
end
"""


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
        # The first cell, with the keys: ahead to it, E, back, E.
        watched, _ = check.play(15, "--click", "Alone@1", "--hold", "w@1.5-5.8", "--hold", "e@6-6.1", "--hold", "s@6.4-13.4", "--hold", "e@13.7-13.8", watch=[RULES.format("done")])
        if [float(v) for v in watched.values()] != [1]:
            check.fail(f"a cell, alone: {watched}")
        project = os.path.join(tmp, "DustRelay-1")  # the one that check.play made
        # Where the server is slower than real time (sanitizers), nobody gets as far in a number of seconds. So in this copy Ben goes by what he sees, and not by the clock.
        script = os.path.join(project, "Assets", "Scripts", "explorer.lua")
        with open(script, encoding="utf-8") as fh:
            text = fh.read()
        for keys, sent in (('input.action_vector("move")', 'vec(0, net.input(self, "go", 0), 0)'), ('input.action_pressed("use")', "used(self)")):
            if text.count(keys) != 1:
                check.fail(f"explorer.lua has no '{keys}'")
            text = text.replace(keys, sent)
        with open(script, "w", encoding="utf-8") as fh:
            fh.write(BEN + text + "\nlocal shown = on_update\nfunction on_update(self, dt)\n    shown(self, dt)\n    if net.mine(self) then play(self, dt) end\nend\n")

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

            def join(name: str, seconds: float):
                watch = [RULES.format("done"), RULES.format("needed"), "=net.player_count()", "=#scene.find_all('Explorer')", "=tostring(scene.find_all('Explorer')[1].position)"]
                return subprocess.Popen([player, "--project", project, "--join", f"127.0.0.1:{port}", "--name", name, "--save-dir", os.path.join(tmp, name), "--headless", "--max-seconds", str(seconds), "--report", "json",
                                         *(a for w in watch for a in ("--watch", w))], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
            try:
                wait("The storm is coming|on port")
                ben = join("Ben", 80)
                wait("Ben is here")
                cleo = join("Cleo", 80)
                seen = {}
                for name, one in (("Ben", ben), ("Cleo", cleo)):
                    out, err = one.communicate(timeout=150)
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
