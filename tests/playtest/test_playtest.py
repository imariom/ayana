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


    # The physics demonstration (polish 4.7, D-136): Sandbox's Scenes/Physics.scene, played through.
    PHYSICS = ["--scene", "Scenes/Physics.scene", "--report", "json"]
    # Run over the coins to the pit, step on the moving platform when it comes, ride it, step off into the
    # low-gravity zone.
    RIDE = ["--hold", "d@0.0-1.6", "--hold", "d@4.8-5.3", "--hold", "d@7.4-8.6"]

    def physics(self, seconds, *args):
        code, out, err = play(*self.PHYSICS, "--max-seconds", str(seconds), *args)
        self.assertEqual(code, 0, err)
        r = json.loads(out[out.index("{\n"):])
        self.assertEqual(r["errors"], 0, r["log"])
        return r["watch"]

    def test_physics_demo_ride_and_low_gravity(self):
        w = self.physics(9.0, *self.RIDE, "--watch", "Player.position", "--watch", "=physics.gravity()",
                         "--watch", "=game.state.score")
        x, y, _ = w["Player.position"]
        self.assertGreater(x, 23.0)  # across the pit: the platform carried the player
        self.assertAlmostEqual(y, 0.5, delta=0.05)
        self.assertEqual(w["=physics.gravity()"], [0, -6, 0])  # inside the zone
        self.assertEqual(w["=game.state.score"], 4)  # the coins at foot height

        # A jump in low gravity reaches the ledge, 8 tiles up.
        w = self.physics(13.0, *self.RIDE, "--hold", "space@8.7-8.8", "--hold", "d@9.8-10.2",
                         "--watch", "Player.position")
        self.assertGreater(w["Player.position"][1], 8.0)

    def test_physics_demo_fast_ball_never_passes_the_moving_wall(self):
        for seconds in (0.15, 0.2, 1.65, 3.1, 4.7):
            w = self.physics(seconds, "--watch", "Fast Ball.position", "--watch", "Moving Wall.position")
            with self.subTest(seconds=seconds):
                self.assertLess(w["Fast Ball.position"][0], w["Moving Wall.position"][0])


    # The effects demonstration (polish 5.7, D-144): Sandbox's Scenes/Effects.scene.
    EFFECTS = ["--scene", "Scenes/Effects.scene", "--report", "json"]
    BOOM = '=scene.find("Explosion"):particle_count()'

    def effects(self, seconds, *args):
        code, out, err = play(*self.EFFECTS, "--max-seconds", str(seconds), *args)
        self.assertEqual(code, 0, err)
        r = json.loads(out[out.index("{\n"):])
        self.assertEqual(r["errors"], 0, r["log"])
        return r["watch"]

    def test_effects_demo_presets_run_and_the_explosion_waits_for_e(self):
        # The looping presets are alive; the explosion has played out after its first second and waits.
        w = self.effects(3.0, "--watch", '=scene.find("Fire"):particle_count()',
                         "--watch", '=scene.find("Rain"):particle_count()', "--watch", self.BOOM,
                         "--watch", "=game.state.bursts")
        self.assertGreater(w['=scene.find("Fire"):particle_count()'], 5)
        self.assertGreater(w['=scene.find("Rain"):particle_count()'], 5)
        self.assertEqual(w[self.BOOM], 0)
        self.assertIsNone(w["=game.state.bursts"])
        # E sets it off again: particles a moment later, and it still exists (When Done: Nothing).
        w = self.effects(3.2, "--hold", "e@3.0-3.05", "--watch", self.BOOM, "--watch", "=game.state.bursts")
        self.assertGreater(w[self.BOOM], 10)
        self.assertEqual(w["=game.state.bursts"], 1)

    def test_effects_demo_the_box_moves_through_the_lamp(self):
        a = self.effects(0.5, "--watch", "Moving Box.position")["Moving Box.position"]
        b = self.effects(3.0, "--watch", "Moving Box.position")["Moving Box.position"]
        self.assertGreater(b[0] - a[0], 3.0)


if __name__ == "__main__":
    PLAYER, SANDBOX = sys.argv[1], sys.argv[2]
    del sys.argv[1:3]
    unittest.main(verbosity=1)
