#!/usr/bin/env python3
"""ayana-player --headless (D-055): deterministic, time-limited playtests with a JSON report.

    test_playtest.py PLAYER SANDBOX_DIR

Runs the Sandbox with scripted input twice (the reports must be identical), checks the report's content,
a project whose script has an error (exit 1, a located diagnostic), and bad options (exit 2). No GPU needed.
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

PLAYER = SANDBOX = None


def play(*args, project=None):
    cmd = [PLAYER, "--headless", "--project", project or SANDBOX, *args]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout, r.stderr


class PlaytestTests(unittest.TestCase):
    # Run right, then jump in place (a jump mid-run lands on a slime and the player respawns).
    RUN = ["--max-seconds", "4", "--seed", "3", "--hold", "d@0.2-2.5", "--hold", "space@3.0-3.1",
           "--watch", "Player.position", "--watch", "=game.state", "--watch", "Player.script.properties",
           "--watch", "=math.random(1000000)", "--watch", "Player.Collider2D.shape", "--watch", "Nobody.position",
           "--report", "json"]

    def test_report_and_determinism(self):
        code, out, err = play(*self.RUN)
        self.assertEqual(code, 0, err)
        code2, out2, _ = play(*self.RUN)
        self.assertEqual(code2, 0)
        self.assertEqual(out, out2, "two runs with the same seed and input differ")
        r = json.loads(out)
        self.assertEqual((r["format"], r["version"], r["frames"], r["errors"]), ("ayana-playtest", 1, 240, 0))
        self.assertAlmostEqual(r["seconds"], 4.0)
        self.assertEqual(r["scene"], "Scenes/Main.scene")
        w = r["watch"]
        x, y, z = w["Player.position"]
        self.assertGreater(x, 4.0)  # started at 2, ran right for 2.3 s
        self.assertIn("score", w["=game.state"])
        self.assertIn("speed", w["Player.script.properties"])
        self.assertEqual(w["Player.Collider2D.shape"], "Capsule")
        self.assertIsInstance(w["=math.random(1000000)"], int)
        self.assertIn("error", w["Nobody.position"])
        self.assertTrue(any("Scripts started" in e["message"] for e in r["log"]))
        self.assertIn("Playtest:", err)  # the log goes to stderr, stdout is only the report

    def test_seed_changes_random(self):
        a = json.loads(play("--max-seconds", "0.5", "--seed", "1", "--watch", "=math.random(1000000)", "--report", "json")[1])
        b = json.loads(play("--max-seconds", "0.5", "--seed", "2", "--watch", "=math.random(1000000)", "--report", "json")[1])
        self.assertNotEqual(a["watch"], b["watch"])

    def test_script_errors_are_reported_with_their_location(self):
        with tempfile.TemporaryDirectory() as tmp:
            project = os.path.join(tmp, "Broken")
            shutil.copytree(SANDBOX, project, ignore=shutil.ignore_patterns("Library"))
            coin = os.path.join(project, "Assets", "Scripts", "coin.lua")
            with open(coin, "a", encoding="utf-8") as f:
                f.write("\nfunction on_start(self)\n  local x = nil\n  x.boom = 1\nend\n")
            with open(coin, encoding="utf-8") as f:
                lines = sum(1 for _ in f)
            report = os.path.join(tmp, "report.json")
            code, _, _ = play("--max-seconds", "0.5", "--report-file", report, project=project)
            self.assertEqual(code, 1)
            with open(report, encoding="utf-8") as f:
                r = json.load(f)
            self.assertGreater(r["errors"], 0)
            located = [e["diagnostic"] for e in r["log"] if "diagnostic" in e]
            self.assertTrue(located)
            self.assertEqual(located[0]["file"], "Scripts/coin.lua")
            self.assertEqual(located[0]["line"], lines - 1)

    def test_repeated_messages_are_counted_once(self):
        with tempfile.TemporaryDirectory() as tmp:
            project = os.path.join(tmp, "Chatty")
            shutil.copytree(SANDBOX, project, ignore=shutil.ignore_patterns("Library"))
            # The HUD is one object: 100 identical lines a frame from it.
            with open(os.path.join(project, "Assets", "Scripts", "hud.lua"), "w", encoding="utf-8") as f:
                f.write("function on_update(self)\n  for i = 1, 100 do warn('chatter') end\nend\n")
            report = os.path.join(tmp, "report.json")
            code, _, _ = play("--max-seconds", "1", "--report-file", report, project=project)
            with open(report, encoding="utf-8") as f:
                r = json.load(f)
            chatter = [e for e in r["log"] if "chatter" in e["message"]]
            self.assertEqual((code, r["warnings"]), (0, 6000))  # every one is still counted
            self.assertLess(len(chatter), 10)
            self.assertEqual(sum(e.get("count", 1) for e in chatter), 6000)

    def test_bad_options(self):
        self.assertEqual(play("--hold", "nokey@1")[0], 2)
        self.assertEqual(play("--max-seconds", "0")[0], 2)
        self.assertEqual(play("--scene", "Scenes/Missing.scene")[0], 2)
        self.assertEqual(play("--bogus")[0], 2)


if __name__ == "__main__":
    PLAYER, SANDBOX = sys.argv[1], sys.argv[2]
    del sys.argv[1:3]
    unittest.main(verbosity=1)
