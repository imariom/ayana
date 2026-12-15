"""Ayana MCP through ayana-mcp (M3-B0, D-164): a stand-in agent, no AI and no network.

The agent starts ayana-mcp before the editor runs: the relay answers the handshake itself and offers editor_status.
Then the editor opens the project with Project Settings > AI on: the relay connects, replays the handshake and says
the tool list changed. The agent lists the editor's tools, reads the scene and sends a Proposal, which waits for the
user. When the editor goes away, the waiting call gets an error instead of hanging.

    test_mcp_relay.py <ayana-mcp> <ayana-editor> <repo root>
"""

import contextlib
import json
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path


@contextlib.contextmanager
def scratch_dir(prefix):
    """A temporary folder whose removal never fails the test: TemporaryDirectory(ignore_cleanup_errors=True)
    for Python 3.9, the minimum the build asks for (cmake/Reflection.cmake)."""
    path = tempfile.mkdtemp(prefix=prefix)
    try:
        yield path
    finally:
        shutil.rmtree(path, ignore_errors=True)

TIMEOUT = 90


class Agent:
    def __init__(self, relay, project):
        self.proc = subprocess.Popen([relay, "--project", str(project)], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.lines = queue.Queue()
        self.next_id = 1
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=self._stderr, daemon=True).start()

    def _read(self):
        for raw in self.proc.stdout:
            self.lines.put(json.loads(raw))

    def _stderr(self):
        for raw in self.proc.stderr:
            print("  [relay]", raw.decode(errors="replace").rstrip(), flush=True)

    def send(self, message):
        self.proc.stdin.write((json.dumps(message) + "\n").encode())
        self.proc.stdin.flush()

    def request(self, method, params=None, wait=True):
        rid = self.next_id
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": rid, "method": method, "params": params or {}})
        return self.receive(lambda m: m.get("id") == rid) if wait else rid

    def receive(self, match, timeout=TIMEOUT):
        end = time.time() + timeout
        while time.time() < end:
            try:
                m = self.lines.get(timeout=max(0.1, end - time.time()))
            except queue.Empty:
                break
            if match(m):
                return m
            print("  (skipped)", json.dumps(m)[:200])
        raise AssertionError("no matching message in time")

    def call(self, name, arguments=None, wait=True):
        return self.request("tools/call", {"name": name, "arguments": arguments or {}}, wait)

    def close(self):
        self.proc.stdin.close()
        self.proc.wait(timeout=20)


def check(ok, what):
    print(("ok    " if ok else "FAIL  ") + what, flush=True)
    if not ok:
        raise AssertionError(what)


def main():
    relay, editor, root = sys.argv[1], sys.argv[2], Path(sys.argv[3])
    with scratch_dir("ayana-mcp-test-") as tmp:
        tmp = Path(tmp)
        project = tmp / "Sandbox"
        shutil.copytree(root / "samples" / "Sandbox", project, ignore=shutil.ignore_patterns("Library"))
        agent = Agent(relay, project)
        editor_proc = None
        try:
            # --- No editor yet --------------------------------------------------------------------------------
            init = agent.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                                "clientInfo": {"name": "ayana-test", "title": "Test Agent", "version": "1"}})
            r = init["result"]
            check(r["protocolVersion"] == "2025-06-18", "offline: the relay answers initialize itself")
            check("isn't connected" in r["instructions"], "offline: the instructions say the editor isn't connected")
            check(r["capabilities"]["tools"].get("listChanged") is True, "offline: tools can change later")
            agent.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
            tools = [t["name"] for t in agent.request("tools/list")["result"]["tools"]]
            check(tools == ["editor_status"], f"offline: one tool, editor_status ({tools})")
            status = agent.call("editor_status")["result"]
            check(status.get("isError") is True and "Project Settings > AI" in status["content"][0]["text"],
                  "offline: a call says what to do")
            # The 2026-07-28 generation works offline too.
            discover = agent.request("server/discover", {"_meta": {"io.modelcontextprotocol/protocolVersion": "2026-07-28"}})
            check(discover["result"].get("resultType") == "complete" and "2026-07-28" in discover["result"]["supportedVersions"],
                  "offline: server/discover")

            # --- The editor opens the project with AI on and this agent allowed --------------------------------
            (project / "Library").mkdir(exist_ok=True)
            (project / "Library" / "ai.ayana").write_text("agents = on\nallow = ayana-test\n")
            log = open(tmp / "editor.log", "w", encoding="utf-8", errors="replace")
            editor_proc = subprocess.Popen([editor, "--project", str(project), "--default-layout",
                                            "--settings-dir", str(tmp / "settings"), "--size", "1280x800",
                                            "--frames", "100000"], stdout=log, stderr=subprocess.STDOUT)
            agent.receive(lambda m: m.get("method") == "notifications/tools/list_changed")
            check(True, "the relay found the editor and said the tools changed")
            tools = [t["name"] for t in agent.request("tools/list")["result"]["tools"]]
            check("get_scene" in tools and "propose" in tools, f"the editor's tools ({', '.join(tools)})")
            scene = agent.call("get_scene")["result"]
            check(not scene.get("isError") and "Player" in scene["content"][0]["text"], "get_scene reads the open scene")
            bad = agent.call("propose", {"operations": [{"op": "rename", "target": "$nobody", "name": "X"}]})["result"]
            check(bad.get("isError") is True, "a Proposal that can't apply is an error the agent can fix")
            pending = agent.call("propose", {"title": "Add a crate", "operations": [
                {"op": "create", "kind": "Cube", "name": "Crate", "position": [2, 0, 0]}]}, wait=False)
            time.sleep(2)
            check(agent.lines.empty(), "a valid Proposal waits for the user")

            # --- The editor goes away ---------------------------------------------------------------------------
            editor_proc.kill()
            editor_proc.wait(timeout=30)
            log.close()
            gone = agent.receive(lambda m: m.get("id") == pending)["result"]
            check(gone.get("isError") is True and "disconnected" in gone["content"][0]["text"],
                  "the waiting call gets an error when the editor goes away")
            status = agent.call("get_scene")["result"]
            check(status.get("isError") is True, "and calls after that say the editor isn't connected")
            agent.close()
            check(agent.proc.returncode == 0, "ayana-mcp exits when the agent closes stdin")
        except BaseException:
            if editor_proc and editor_proc.poll() is None:
                editor_proc.kill()
            if (tmp / "editor.log").exists():
                print((tmp / "editor.log").read_text(encoding="utf-8", errors="replace")[-4000:])
            raise
        finally:
            if agent.proc.poll() is None:
                agent.proc.kill()
    print("ayana-mcp: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
