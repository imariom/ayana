#!/usr/bin/env python3
"""The recovery copy end to end (D-093): the editor really dies with unsaved work, and the next run restores it.

    test_recovery.py EDITOR REPO_DIR

Needs a GPU and a window server (the editor is real), so it carries the "gpu" label.
"""

import os
import shutil
import subprocess
import sys
import tempfile


def run(editor: str, project: str, stage: str, frames: int) -> subprocess.CompletedProcess:
    return subprocess.run([editor, "--project", project, "--debug-recovery", stage, "--frames", str(frames)],
                          capture_output=True, text=True, timeout=120, errors="replace")


def lines(result: subprocess.CompletedProcess) -> list:
    return [l.split("recovery: ", 1)[1] for l in (result.stdout + result.stderr).splitlines() if "recovery: " in l]


def files(project: str, extension: str) -> list:
    folder = os.path.join(project, "Library", "Recovery")
    return sorted(f for f in os.listdir(folder) if f.endswith(extension)) if os.path.isdir(folder) else []


def main(editor: str, repo: str) -> int:
    failed = []

    def expect(what: str, found: list, wanted: str) -> None:
        if wanted not in found:
            failed.append(f"{what}: expected '{wanted}' in {found}")

    with tempfile.TemporaryDirectory() as tmp:
        for way in ("crash-edit", "crash-play"):
            project = os.path.join(tmp, way)
            shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project,
                            ignore=lambda d, names: [n for n in names if n == "Library"])
            scene = os.path.join(project, "Assets", "Scenes", "Main.scene")
            with open(scene, "rb") as f:
                original = f.read()

            crashed = run(editor, project, way, 60)
            if crashed.returncode == 0:
                failed.append(f"{way}: the editor should have died")
            playing = "true" if way == "crash-play" else "false"
            expect(way, lines(crashed), f"copy kept true, playing {playing}, in the file false; now the process dies")
            if len(files(project, ".recovery")) != 1:
                failed.append(f"{way}: expected one copy, found {files(project, '.recovery')}")
            with open(scene, "rb") as f:
                if f.read() != original:
                    failed.append(f"{way}: the scene file changed")

            # Looking and leaving ("Not Now", or closing) keeps the copy for next time.
            looked = run(editor, project, "show", 20)
            expect(way + " show", lines(looked), "found 1 copy, object in the opened scene false, dirty false")
            if len(files(project, ".recovery")) != 1:
                failed.append(f"{way}: looking at the copy lost it: {files(project, '.recovery')}")

            restored = lines(run(editor, project, "restore", 60))
            expect(way, restored, "found 1 copy, object in the opened scene false, dirty false")
            expect(way, restored, "restored true, object true, dirty true, in the file false")
            expect(way, restored, "this session keeps a copy true, older copies left 0")
            expect(way, restored, "after Save: in the file true, dirty false, copy false")
            if files(project, ".recovery"):
                failed.append(f"{way}: copies left after saving: {files(project, '.recovery')}")
            print(f"{way}: died with exit {crashed.returncode}, restored")

            # Nothing is offered after a normal run.
            expect(way + " clean", lines(run(editor, project, "show", 20)),
                   "found 0 copies, object in the opened scene true, dirty false")

        # A script written while the game plays (D-418).
        project = os.path.join(tmp, "code")
        shutil.copytree(os.path.join(repo, "samples", "Sandbox"), project,
                        ignore=lambda d, names: [n for n in names if n == "Library"])
        crashed = run(editor, project, "crash-code", 60)
        if crashed.returncode == 0:
            failed.append("crash-code: the editor should have died")
        expect("crash-code", lines(crashed), "code kept true, playing true, in the file false; now the process dies")
        restored = lines(run(editor, project, "restore-code", 60))
        expect("restore-code", restored, "found 1, code restored true, in the file false, scene dirty false")
        expect("restore-code", restored, "code after Save: in the file true, copy false")
        if files(project, ".recovery"):
            failed.append(f"restore-code: copies left after saving: {files(project, '.recovery')}")

    for f in failed:
        print("FAILED:", f)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
