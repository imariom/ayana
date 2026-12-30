#!/usr/bin/env python3
"""The Caravan sample (TODO 7.4 d, D-417): its files are what tools/samples/gen_caravan.py writes, and its packages are those of packages/.
Then, without a window: its whole story from Mira's first words to the caravan at the well, what the sun and the shade do, a dash by its key, and
going on from a saved game, in Portuguese.

    test_caravan.py PLAYER REPO_DIR
"""

import filecmp
import os
import sys
import tempfile

from check import Check

RESULT = "=scene.find('Game'):script('game').result()"

# Says what's chosen in a conversation, by the words of the choices, and goes on until it ends.
STORY = """
local function chat(name, ...)
    local who, picks = scene.find(name), { ... }
    me.position = who.position + vec(0.8, 0.2, 0.8)
    wait(0.1)
    talk.start("Talks/" .. name:lower() .. ".txt", who)
    for i = 1, 30 do
        if not talk.talking() then break end
        local list = talk.choices()
        if #list == 0 then
            talk.go_on()
        else
            local want, picked = table.remove(picks, 1) or error(name .. " asks more than expected: " .. table.concat(list, " / ")), false
            for n, words in list do
                if not picked and words:find(want, 1, true) then
                    picked = true
                    talk.choose(n)
                end
            end
            if not picked then error(`{name} has no choice "{want}": ` .. table.concat(list, " / ")) end
        end
        wait(0.03)
    end
    if talk.talking() or #picks > 0 then error("the conversation with " .. name .. " didn't end as expected") end
    wait(0.05)
end

local function must(ok, what) if not ok then error("not so: " .. what, 2) end end

local function story()
    chat("Mira", "What can I do")
    must(quests.is("welcome", "done") and quests.is("skins", "active"), "Mira asks for the skins")
    for i, skin in scene.find_all("Skin") do
        me.position = skin.position + vec(0.5, 0.5, 0)
        wait(0.1)
        use(skin)
        wait(0.05)
    end
    must(bag.count("skin") == 3 and #scene.find_all("Skin") == 0, "three skins are picked up")
    chat("Mira")
    must(bag.count("skin") == 0 and quests.is("beacon", "active"), "Mira takes them and asks for the beacon")
    local coins = bag.count("coin")
    chat("Omar", "Oil", "hat", "Not today")
    must(bag.count("coin") == coins - 11 and bag.has("oil") and bag.has("hat"), "Omar sells oil and a hat")
    for i = 1, 20 do if bag.at(i) == "hat" then bag.use(i) break end end
    must(stats.get("shade") == 1.5, "the hat gives shade")
    me.position = on_ground(0, -59) + vec(0, 0.3, 0)
    wait(0.1)
    use(scene.find("Beacon"))
    wait(0.1)
    must(not bag.has("oil") and scene.find("Beacon Fire").active, "the oil burns")
    chat("Mira")
    must(quests.is("beacon", "done"), "Mira sees the light")
    wait(17)
    print("the story ends")
end
"""


def play_with(more: str, start: str):
    def change(project: str) -> None:
        with open(os.path.join(project, "Assets", "Scripts", "game.lua"), "a", encoding="utf-8") as fh:
            fh.write(f"\n{more}\nlocal at_first = on_start\nfunction on_start(self)\n    at_first(self)\n    run(function() wait(0.1)\n{start}\n    end)\nend\n")
    return change


def main(player: str, repo: str) -> int:
    with tempfile.TemporaryDirectory(prefix="ayana-caravan-") as tmp:
        check = Check(player, repo, "Caravan", tmp)
        check.as_written()
        for root, _, files in os.walk(os.path.join(repo, "packages")):
            for name in files:
                rel = os.path.relpath(os.path.join(root, name), os.path.join(repo, "packages"))
                copy = os.path.join(check.sample, "Packages", rel)
                if not os.path.isfile(copy) or not filecmp.cmp(os.path.join(root, name), copy, shallow=False):
                    check.fail(f"Packages/{rel} isn't the one in packages/: run gen_caravan.py again")

        # The whole story, and then the next day's: the game goes on from what was saved.
        saves = os.path.join(tmp, "saves")
        watched, log = check.play(23, "--save-dir", saves, watch=[RESULT, "=scene.find('End').active", "=scene.find('Wagon 1').position"],
                                  change=play_with(STORY, "begin(self) story() save_game()"))
        result, end, wagon = watched.values()
        if "the story ends" not in log or not result["ended"] or not end or result["done"] != ["beacon", "skins", "welcome"] or abs(wagon[0] + 9) > 1 or abs(wagon[2] + 9) > 1:
            check.fail(f"the story: {watched}\n{log[-1500:]}")
        watched, _ = check.play(1, "--save-dir", saves, watch=[RESULT, "=scene.find('Beacon Fire').active"], change=play_with("", "go_on(self) other_language(self)"))
        again, lit = watched.values()
        if again["coins"] != result["coins"] or again["done"] != result["done"] or not again["hat"] or not lit or again["language"] != "pt":
            check.fail(f"going on: {watched}, after {result}")

        # The sun drinks, the shade doesn't, and the well gives.
        for x, z, least, most in ((20, 14, 90, 96), (8, 5.6, 99.9, 100), (2.5, 0, 99.9, 100)):
            watched, _ = check.play(4, watch=[RESULT], change=play_with("", f"begin(self) me.position = on_ground({x}, {z}) + vec(0, 0.2, 0)"))
            if not least <= watched[RESULT]["water"] <= most:
                check.fail(f"water at {x}, {z}: {watched}")

        # Shift while walking is a dash: faster for a moment, and it costs breath.
        far = {}
        for dash in (False, True):
            watched, _ = check.play(2, "--hold", "w@0.6-1.6", *(("--hold", "shift@1-1.1") if dash else ()), watch=["=scene.find('Explorer').position", "=scene.find('Explorer'):script('stats').get('stamina')"],
                                    change=play_with("", "begin(self) me.position = on_ground(3, 6) + vec(0, 0.2, 0)"))
            (x, _, z), breath = watched.values()
            far[dash] = ((x - 3) ** 2 + (z - 6) ** 2) ** 0.5
            if (breath < 50) != dash:
                check.fail(f"dash {dash}: {watched}")
        if far[True] < far[False] + 1.5:
            check.fail(f"a dash goes no further: {far}")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
