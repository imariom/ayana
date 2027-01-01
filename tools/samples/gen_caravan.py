#!/usr/bin/env python3
"""Writes samples/Caravan (TODO 7.4 d, D-417): an outpost in the desert, with its people, their quests, a bag and the sun. It uses the four gameplay packages of
packages/, which are copied into it.

    gen_caravan.py

The explorer's model isn't written by it: it's the one tools/samples/make_explorer.py made, as in Dust Relay. The desert is Dust Relay's too, with other
places kept clear.
"""

import json
import math
import os
import random
import re

import gen_dustrelay as d
import gen_highland as h
import gen_threshold as t
from gen_atrium import aim, look
from kit import ROOT, Sample, num, rect, turn, vec, words

s = d.s = Sample("Caravan")
SKINS = [(-34, 22), (30, 30), (24, -30)]
PEOPLE = {"Mira": ((3.2, -2.4), -60, (0.75, 1.1, 1.5)), "Omar": ((-7, 3), 125, (1.7, 1.05, 0.6)), "Zuri": ((7.2, 4.4), -140, (0.8, 1.5, 0.8))}
TENTS = [(-8.2, 4.4), (8, 5.6)]
TOWER = (0, -62)
ROAD = [(-80, -52), (-40, -44), (-16, -22), (-9, -9)]
d.CELLS, d.TENTS = SKINS + ROAD, TENTS + [TOWER, (0, 14)]
GOLD, INK, LIGHT, BLUE = (1, 0.8, 0.42, 1), (0.05, 0.06, 0.1, 0.9), (0.2, 0.2, 0.28, 1), (0.45, 0.75, 1, 1)
UP = (0, 1, 0)

# --- What there is, what's asked, and what's said ---

ITEMS = {
    "coin": {"name": "item.coin", "about": "item.coin.about", "stack": 999, "color": [1, 0.78, 0.3]},
    "skin": {"name": "item.skin", "about": "item.skin.about", "stack": 5, "color": [0.45, 0.62, 0.95]},
    "flask": {"name": "item.flask", "about": "item.flask.about", "stack": 5, "price": 3, "use": {"water": 45}, "color": [0.35, 0.85, 1]},
    "hat": {"name": "item.hat", "about": "item.hat.about", "price": 6, "wear": "head", "gives": {"shade": 1.5}, "color": [0.9, 0.85, 0.6]},
    "oil": {"name": "item.oil", "about": "item.oil.about", "price": 5, "color": [0.75, 0.45, 0.2]},
}
STATS = {"water": {"max": 100}, "stamina": {"max": 60, "regen": 15, "wait": 0.8}, "shade": 0, "speed": 4.4}
ABILITIES = {
    "dash": {"cost": {"stamina": 20}, "cooldown": 0.6, "self": {"speed": {"times": 3.2, "seconds": 0.28}}},
    "cloak": {"cost": {"stamina": 40}, "cooldown": 14, "self": {"shade": {"plus": 5, "seconds": 9}}},
}
QUESTS = {
    "welcome": {"name": "quest.welcome", "steps": [{"text": "quest.welcome.1", "on": "talked:Mira"}], "next": "skins"},
    "skins": {"name": "quest.skins", "steps": [{"text": "quest.skins.1", "have": "skin", "count": 3}, {"text": "quest.skins.2", "on": "talked:Mira", "take": {"skin": 3}}],
              "gives": {"coin": 12}, "next": "beacon"},
    "beacon": {"name": "quest.beacon", "steps": [{"text": "quest.beacon.1", "have": "oil"}, {"text": "quest.beacon.2", "on": "beacon", "take": {"oil": 1}}, {"text": "quest.beacon.3", "on": "talked:Mira"}],
               "gives": {"coin": 20}},
    "sand": {"name": "quest.sand", "steps": [{"text": "quest.sand.1", "on": "ability:dash", "count": 3}, {"text": "quest.sand.2", "on": "talked:Zuri"}]},
}
TALKS = {
    "mira": """# The keeper of the well.
== start
? quest.beacon is done -> after
? quest.beacon is active -> beacon
? quest.skins is active and item.skin >= 3 -> brought
? quest.skins is active -> looking
Mira: A traveller! The well is nearly dry, and the caravan with our water can't find us.
* What can I do? -> help
* Is there water for me? -> drink

== help
Mira: Three water skins were lost in the dunes. Look for the blue light over them.
Mira: And mind the sun. It drinks from you when you aren't in the shade.

== looking
Mira: You have {item.skin} of the three skins. The blue light shows them.
* Is there water for me? -> drink
* I'll go on looking.

== drink
Mira: Always, for who helps. Stand by the well and drink.

== brought
Mira: All three! Take these coins.
Mira: One more thing. The old tower in the north has a beacon. With oil, it would show the caravan the way. Omar sells oil.

== beacon
? quest.lit is active -> beacon
? lit -> lit
Mira: Oil from Omar, then north to the tower. It's a long way without shade.

== lit
Mira: I see the light from here! Listen... bells. They're coming.

== after
Mira: The caravan is here, and the well is full. Stay as long as you like, {name}.
""",
    "omar": """# He sells.
== start
Omar: Look, look. You have {item.coin} coins, I have everything.
* [item.coin >= 5 and quest.beacon is active and item.oil < 1] Oil for the beacon: 5 coins. -> oil
* [item.coin >= 6 and not hat] A sun hat: 6 coins. -> hat
* [item.coin >= 3] A flask of water: 3 coins. -> flask
* Not today.
Omar: The sun is patient. So am I.

== oil
! take coin 5
! give oil
Omar: Careful with fire up there.
-> start

== hat
! take coin 6
! give hat
! set hat
Omar: Open your bag and put it on. A hat in a bag shades nobody.
-> start

== flask
! take coin 3
! give flask
Omar: Drink it before you need it.
-> start
""",
    "zuri": """# She teaches.
== start
? quest.sand is done -> friend
? quest.sand is active -> waiting
Zuri: You walk like someone who has all day. The desert hasn't.
* Can you teach me? -> teach
* I like walking.

== teach
! start sand
Zuri: Dash. Three times, quick as a lizard. Then come back.

== waiting
? moved -> done
Zuri: Three times, I said. Shift, and mind your breath.

== done
! do teach
Zuri: Good. Now the cloak: pull it over your head, and for a while the sun can't find you.

== friend
Zuri: Cloak first, then dash. You'll be at the tower before the sun knows it.
""",
}
TALKS["mira"] = TALKS["mira"].replace("? quest.lit is active -> beacon\n", "")
# The same in Portuguese, in the order of the lines above.
TALKS_PT = {
    "mira": ["Um viajante! O poço está quase seco, e a caravana que traz a nossa água não nos encontra.", "Que posso fazer?", "Há água para mim?",
             "Três odres de água perderam-se nas dunas. Procura a luz azul por cima deles.", "E cuidado com o sol. Ele bebe de ti quando não estás à sombra.",
             "Tens {item.skin} dos três odres. A luz azul mostra onde estão.", "Há água para mim?", "Vou continuar a procurar.",
             "Sempre, para quem ajuda. Fica junto ao poço e bebe.",
             "Os três! Leva estas moedas.", "Mais uma coisa. A velha torre, a norte, tem um farol. Com óleo, mostraria o caminho à caravana. O Omar vende óleo.",
             "Óleo do Omar, e depois a torre, a norte. É um longo caminho sem sombra.",
             "Vejo a luz daqui! Ouve... sinos. Já vêm.",
             "A caravana chegou, e o poço está cheio. Fica o tempo que quiseres, {name}."],
    "omar": ["Vê, vê. Tens {item.coin} moedas, eu tenho tudo.", "Óleo para o farol: 5 moedas.", "Um chapéu de sol: 6 moedas.", "Um cantil de água: 3 moedas.", "Hoje não.",
             "O sol é paciente. Eu também.", "Cuidado com o fogo lá em cima.", "Abre o saco e põe-no. Um chapéu no saco não faz sombra a ninguém.", "Bebe antes de precisares."],
    "zuri": ["Andas como quem tem o dia todo. O deserto não tem.", "Podes ensinar-me?", "Gosto de andar.", "Corre de repente. Três vezes, rápido como um lagarto. Depois volta.",
             "Três vezes, disse eu. Shift, e atenção ao fôlego.", "Bem. Agora a capa: puxa-a sobre a cabeça, e por um tempo o sol não te encontra.",
             "Primeiro a capa, depois a corrida. Chegas à torre antes de o sol dar por isso."],
}
WORDS = {
    "item.coin": ("Coin", "Moeda"), "item.coin.about": ("Omar likes these.", "O Omar gosta delas."),
    "item.skin": ("Water Skin", "Odre de água"), "item.skin.about": ("One of the three that Mira misses.", "Um dos três que faltam à Mira."),
    "item.flask": ("Flask", "Cantil"), "item.flask.about": ("Drink it when the sun has had too much of you.", "Bebe-o quando o sol já te levou demais."),
    "item.hat": ("Sun Hat", "Chapéu de sol"), "item.hat.about": ("Worn, the sun takes less than half as much.", "Na cabeça, o sol leva menos de metade."),
    "item.oil": ("Lamp Oil", "Óleo"), "item.oil.about": ("For the beacon on the tower.", "Para o farol da torre."),
    "quest.welcome": ("The outpost", "O posto"), "quest.welcome.1": ("Talk to Mira by the well", "Fala com a Mira junto ao poço"),
    "quest.skins": ("Lost water", "Água perdida"), "quest.skins.1": ("Find the water skins", "Encontra os odres de água"), "quest.skins.2": ("Bring them to Mira", "Leva-os à Mira"),
    "quest.beacon": ("A light in the north", "Uma luz a norte"), "quest.beacon.1": ("Buy oil from Omar", "Compra óleo ao Omar"),
    "quest.beacon.2": ("Light the beacon on the tower in the north", "Acende o farol na torre, a norte"), "quest.beacon.3": ("Tell Mira", "Conta à Mira"),
    "quest.sand": ("Like a lizard", "Como um lagarto"), "quest.sand.1": ("Dash with Shift", "Corre com Shift"), "quest.sand.2": ("Go back to Zuri", "Volta à Zuri"),
    "bag.use": ("Use", "Usar"), "bag.wear": ("Wear", "Vestir"),
    "hud.water": ("Water", "Água"), "hud.stamina": ("Breath", "Fôlego"),
    "hud.keys": ("WASD: go   Shift: dash   E: talk, take   Tab: bag   Esc: menu", "WASD: andar   Shift: correr   E: falar, apanhar   Tab: saco   Esc: menu"),
    "hud.keys.cloak": ("WASD: go   Shift: dash   Q: cloak   E: talk, take   Tab: bag   Esc: menu", "WASD: andar   Shift: correr   Q: capa   E: falar, apanhar   Tab: saco   Esc: menu"),
    "hint.talk": ("E: talk to", "E: falar com"), "hint.take": ("E: take the water skin", "E: apanhar o odre"), "hint.light": ("E: light the beacon", "E: acender o farol"),
    "hint.oil": ("The beacon needs oil", "O farol precisa de óleo"),
    "say.faint": ("The sun was too much. Mira carried you back", "O sol foi demais. A Mira trouxe-te de volta"), "say.cloak": ("You've learned the cloak: Q", "Aprendeste a usar a capa: Q"),
    "say.done": ("Done:", "Feito:"), "say.full": ("Your bag is full", "O saco está cheio"),
    "menu.about": ("The well is running dry. Help the outpost,\\nand don't let the sun drink you.", "O poço está a secar. Ajuda o posto,\\ne não deixes que o sol te beba."),
    "menu.new": ("Begin", "Começar"), "menu.go_on": ("Go on", "Continuar"), "menu.language": ("Português", "English"),
    "end.title": ("The caravan is here", "A caravana chegou"), "end.text": ("The well is full. Thank you.", "O poço está cheio. Obrigado."), "menu.stay": ("Stay a while", "Ficar mais um pouco"),
}


def keyed():
    """The conversations with a key on each line, as the Dialogue panel gives them, and the strings of both languages."""
    english, portuguese, talks = {}, {}, {}
    for key, (en, pt) in WORDS.items():
        english[key], portuguese[key] = en, pt
    for name, text in TALKS.items():
        out, part, counts, others = [], "", {}, list(TALKS_PT[name])
        for line in text.splitlines():
            if m := re.match(r"== (\w+)$", line):
                part = m[1]
            elif m := re.match(r"(\* (?:\[.*?\] )?|\w+: )(.*?)( -> \w+)?$", line) if line[:1] not in "?!#-" else None:
                counts[part] = counts.get(part, 0) + 1
                key = f"{name}.{part}.{counts[part]}"
                english[key], portuguese[key] = m[2], others.pop(0)
                line = f"{m[1]}{m[2]} @{key}{m[3] or ''}"
            out.append(line)
        assert not others, (name, others)
        talks[name] = "\n".join(out) + "\n"
    return talks, english, portuguese


# --- The scripts ---

EXPLORER = """-- The explorer: walks, dashes and pulls the cloak over their head. What they have, know and are asked to do is in the packages' scripts beside this one.
local look, view, spot, going = nil, nil, nil, 0
local cloaked = 0

function on_start(self)
    look, view, spot = self:find_child("Look"), scene.find("Main Camera"), self.position
    events.on("ability:cloak", function() cloaked = 9 end)
end

function on_fixed_update(self, dt)
    local want = if scene.find("Game"):script("game").playing() then input.action_vector("move") else vec(0, 0, 0)
    local a = math.rad(view.rotation_3d.y)
    local ahead = vec(-math.sin(a), 0, -math.cos(a))
    local move = vec(-ahead.z * want.x + ahead.x * want.y, 0, ahead.x * want.x + ahead.z * want.y)
    local speed = self:script("stats").get("speed") -- a dash changes it for a moment
    self.velocity = vec(move.x * speed, self.velocity.y, move.z * speed)
    if vector.magnitude(move) > 0.1 then
        local facing = self.forward
        facing += (vector.normalize(move) + vec(facing.z, 0, -facing.x) * 0.02 - facing) * math.min(1, dt * 11)
        self:look_at(self.position + vec(facing.x, 0, facing.z))
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    local moved = self.position - spot
    spot = self.position
    going += (math.min(15, math.sqrt(moved.x ^ 2 + moved.z ^ 2) / dt) - going) * math.min(1, dt * 14)
    cloaked = math.max(cloaked - dt, 0)
    if scene.find("Game"):script("game").playing() then
        if input.action_pressed("dash") and going > 1 then self:script("abilities").use("dash") end
        if input.action_pressed("cloak") then self:script("abilities").use("cloak") end
    end
    local clip = if going > 7 then "Sprint" elseif going > 2.6 then "Run" elseif going > 0.3 then "Walk" else "Idle"
    if look.Animator3D.clip ~= clip then look:play_clip(clip, 0.18) end
    look.MeshRenderer.material.baseColor = if cloaked > 0 then vec(0.45, 0.6, 1) else vec(1, 1, 1)
end
"""

GAME = """-- What this game does with the packages: who's near, the sun, the screen, and saving.
local PLACES = { %(shade)s } -- where there's shade
local TOWER = vec(%(tower)s)
local PEOPLE = { "Mira", "Omar", "Zuri" }
local SLOT = "caravan"

local me, bag, stats, quests, talk, can = nil, nil, nil, nil, nil, nil
local on, menu_open, words_left, ended, time_since = false, true, 0, false, 0

local function say(words)
    ui.set_text("Say", words)
    words_left = 4
end

local function flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2) end
local function on_ground(x, z) return scene.find("Desert"):terrain_point(vec(x, 0, z)) end

-- Whether the keys are the explorer's.
function playing() return on and not talk.talking() and not scene.find("Bag"):script("bag").shown() end

local function cursor() input.set_cursor_locked(playing()) end

function save_game()
    local at = me.position
    save.write(SLOT, json.encode({ bag = bag.saved(), stats = stats.saved(), quests = quests.saved(), talk = talk.saved(), can = can.saved(), at = { at.x, at.y, at.z } }))
end

local function load_game()
    local from = json.decode(save.read(SLOT))
    talk.restore(from.talk)
    can.restore(from.can)
    quests.restore(from.quests)
    bag.restore(from.bag)
    stats.restore(from.stats)
    me.position = vec(from.at[1], from.at[2] + 0.1, from.at[3])
    if talk.get("lit") then scene.find("Beacon Fire").active = true end
    if quests.is("beacon", "done") then scene.find("Caravan"):script("caravan").arrive(true) end
    ended = quests.is("beacon", "done")
end

-- What there is to do, at the top left.
local function write_quests()
    local lines = {}
    for _, id in quests.list() do
        local step, is, want = quests.step(id)
        table.insert(lines, text.get(quests.about(id).name) .. "\\n   " .. text.get(step) .. (if want > 1 then `  {is}/{want}` else ""))
    end
    ui.set_text("Quests", table.concat(lines, "\\n"))
end

local function write_language()
    write_quests()
    ui.set_text("Keys", text.get(if can.knows("cloak") then "hud.keys.cloak" else "hud.keys"))
end

local function open_menu(open)
    menu_open, on = open, not open
    ui.show("Menu", open)
    ui.show("Play", not open)
    cursor()
end

function on_start(self)
    scene.instantiate("Packages/ayana.items/Prefabs/Bag.prefab")
    scene.instantiate("Packages/ayana.dialogue/Prefabs/Talk.prefab")
    me = scene.find("Explorer")
    bag, stats, quests, talk, can = me:script("inventory"), me:script("stats"), me:script("quests"), me:script("dialogue"), me:script("abilities")
    text.set_language(save.get("language", text.language()))
    talk.set("name", "Ayo")
    can.learn("dash")
    ui.show("Go On", save.read(SLOT) ~= nil)
    open_menu(true)

    events.on("quests", write_quests)
    events.on("quest_step:sand", function() talk.set("moved", true) end)
    events.on("dialogue", function()
        ui.show("Bars", not talk.talking()) -- the words are where they are
        if on then cursor() end
    end)
    events.on("dialogue_do:teach", function()
        can.learn("cloak")
        say(text.get("say.cloak"))
        write_language()
    end)
    for _, id in { "welcome", "skins", "beacon", "sand" } do
        events.on("quest_done:" .. id, function()
            audio.play("Sounds/done.wav", 0.6)
            if id ~= "welcome" then say(text.get("say.done") .. " " .. text.get(quests.about(id).name)) end
        end)
    end
    events.on("quest_done:beacon", function()
        ended = true
        scene.find("Caravan"):script("caravan").arrive(false)
        timer.after(16, function()
            on = false
            ui.show("End", true)
            cursor()
        end)
    end)
    events.on("stat_empty:water", function() -- the sun was too much
        if not on then return end
        on = false
        screen.fade(1, 0.8)
        timer.after(1.2, function()
            me.position = on_ground(1.5, 3) + vec(0, 0.1, 0)
            stats.set("water", 60)
            screen.fade(0, 0.8)
            on = true
            say(text.get("say.faint"))
        end)
    end)
end

-- The menu's buttons.
function begin(self)
    open_menu(false)
    if quests.state("welcome") == "new" then quests.start("welcome") end
    write_language()
end

function go_on(self)
    load_game()
    open_menu(false)
    write_language()
end

function other_language(self)
    text.set_language(if text.language() == "en" then "pt" else "en")
    save.set("language", text.language())
    write_language()
end

function stay(self)
    ui.show("End", false)
    on = true
    cursor()
end

-- 1 in the shade, 0 in the sun.
function shade()
    for _, p in PLACES do
        if flat(p, me.position) < p.y then return 1 end
    end
    return 0
end

-- Whoever or whatever E is for now, and the words for it.
local function near()
    for _, name in PEOPLE do
        local who = scene.find(name)
        if flat(who.position, me.position) < 2.6 then return who, text.get("hint.talk") .. " " .. name end
    end
    for _, skin in scene.find_all("Skin") do
        if flat(skin.position, me.position) < 2.4 then return skin, text.get("hint.take") end
    end
    if flat(TOWER, me.position) < 4.5 and not talk.get("lit") then
        if bag.has("oil") then return scene.find("Beacon"), text.get("hint.light") end
        return nil, text.get("hint.oil")
    end
    return nil, ""
end

local function use(it)
    if it.name == "Beacon" then
        talk.set("lit", true)
        scene.find("Beacon Fire").active = true
        events.emit("beacon")
    elseif it.tag == "Skin" then
        if it:script("pickup").take(me) == 0 then say(text.get("say.full")) else audio.play("Sounds/take.wav", 0.6) end
    else
        it:look_at(vec(me.position.x, it.position.y, me.position.z))
        talk.start("Talks/" .. it.name:lower() .. ".txt", it)
    end
end

function on_update(self, dt)
    if input.pressed("escape") and not menu_open and on then
        save_game()
        ui.show("Go On", true)
        return open_menu(true)
    end
    if not on or dt == 0 then return end
    local screen_bag = scene.find("Bag"):script("bag")
    if input.action_pressed("bag") and not talk.talking() then
        if screen_bag.shown() then screen_bag.hide() else screen_bag.show(me) end
        cursor()
    end

    -- The sun drinks. Shade, a hat and the cloak help; the well gives.
    local at_well = flat(vec(0, 0, 0), me.position) < 4
    if at_well then stats.add("water", 25 * dt)
    elseif shade() == 0 and not talk.talking() then stats.add("water", -1.7 * dt / (1 + stats.get("shade"))) end

    local it, hint = nil, ""
    if playing() then it, hint = near() end
    ui.set_text("Hint", hint)
    if it and input.action_pressed("use") then use(it) end

    ui.set_value("Water", stats.part("water"))
    ui.set_value("Breath", stats.part("stamina"))
    if words_left > 0 then
        words_left -= dt
        if words_left <= 0 then ui.set_text("Say", "") end
    end
    time_since += dt
    if time_since > 10 and playing() then
        time_since = 0
        save_game()
    end
end

function result()
    return { coins = bag.count("coin"), water = stats.get("water"), active = quests.list(), done = quests.list("done"), hat = bag.wears("head") ~= nil, language = text.language(), ended = ended,
        says = if talk.line() then talk.line().text else "", choices = talk.choices() }
end
"""

CARAVAN = """-- The caravan: it waits far away, and comes along the road once it has seen the beacon.
local ROAD = { %(road)s }
local ground, wagons, gone = nil, {}, -1

local function at(way) -- so far along the road
    for i = 1, #ROAD - 1 do
        local a, b = ROAD[i], ROAD[i + 1]
        local long = vector.magnitude(b - a)
        if way <= long or i == #ROAD - 1 then
            local p = a + (b - a) * math.clamp(way / long, 0, 1)
            return ground:terrain_point(vec(p.x, 0, p.z)), (b - a) / long
        end
        way -= long
    end
end

local function whole()
    local n = 0
    for i = 1, #ROAD - 1 do n += vector.magnitude(ROAD[i + 1] - ROAD[i]) end
    return n
end

local function place()
    for i, wagon in wagons do
        local p, way = at(math.max(gone - (i - 1) * 5.5, 0))
        wagon.position = p + vec(0, 0.1, 0)
        wagon:look_at(wagon.position + way)
    end
end

function on_enable(self)
    ground = scene.find("Desert")
    for i = 1, 3 do wagons[i] = self:find_child("Wagon " .. i) end
end

function arrive(at_once)
    for _, wagon in wagons do wagon.active = true end
    gone = if at_once then whole() else whole() - 62
    place()
end

function on_update(self, dt)
    if gone < 0 or gone >= whole() then return end
    gone = math.min(gone + dt * 4, whole())
    place()
end
"""

FOLLOW = """-- Follows the explorer. The mouse or the right stick looks around.
properties = { distance = 6, height = 1.6, speed = 0.12 }

local who, rules, turn, tilt = nil, nil, 20, -14

function on_start(self)
    who, rules = scene.find("Explorer"), scene.find("Game")
end

function on_late_update(self, dt)
    if input.cursor_locked() and rules:script("game").playing() then
        local m = input.mouse_delta()
        turn -= m.x * properties.speed
        tilt -= m.y * properties.speed
        local pad = input.pad_stick("right")
        turn -= pad.x * 130 * dt
        tilt += pad.y * 90 * dt
    end
    tilt = math.clamp(tilt, -60, 20)
    local a, b = math.rad(turn), math.rad(tilt)
    local ahead = vec(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local eye = who.position + vec(0, properties.height, 0)
    local to = eye - ahead * properties.distance
    local hit = physics.cast_sphere(eye, to, 0.25, who)
    if hit then to = eye + (to - eye) * math.max(hit.fraction - 0.02, 0.15) end
    self.position = to
    self.rotation_3d = vec(tilt, turn, 0)
end
"""

# --- The scene ---

mesh = d.mesh
WOOD, CLOTH, RED, STONE, IRON = (0.42, 0.27, 0.15, 0.85, 0), (0.86, 0.78, 0.62, 0.95, 0), (0.62, 0.2, 0.13, 0.95, 0), (0.62, 0.47, 0.34, 0.95, 0), (0.18, 0.16, 0.15, 0.6, 0.7)
STATS_LUA, ABILITIES_LUA = "Packages/ayana.stats/Scripts/stats.lua", "Packages/ayana.stats/Scripts/abilities.lua"


def scripts(*files) -> str:
    """Several scripts on one object: (path, {property: value})."""
    entries = []
    for path, properties in files:
        made = []
        for key, value in properties.items():
            said = f"type Bool flag {str(value).lower()}" if isinstance(value, bool) else f"type Number number {num(value)}" if not isinstance(value, str) else f'type String text "{value}"'
            made.append(f'{{ name "{key}" {said} }}')
        entries.append(f'{{ id {s.guid("script", path)} language Lua path "{path}" className "" enabled true properties [ {" ".join(made)} ] }}')
    return f"  Scripts {{ entries [ {' '.join(entries)} ] }}"


def explorer(color=(1, 1, 1), clip="Idle") -> str:
    return f"  MeshRenderer {{ model {s.asset('Models/Explorer.glb')} material {{ baseColor {vec(*color)} }} }}\n  Animator3D {{ clip \"{clip}\" startAnywhere true }}"


def scene(heights):
    def at(x, z, up=0.0):
        return (x, h.height_at(heights, x, z) + up, z)

    def layer(name, file, size, rough):
        return f'{{ name "{name}" texture {s.asset(f"Terrain/{file}.png")} normalMap {s.asset(f"Terrain/{file}_normal.png")} size {num(size)} roughness {num(rough)} }}'

    def part(name, parent, kind, look_, pos, scale, rot=(0, 0, 0, 1), solid=False):
        return s.entity(name, mesh(kind, look_), *(["  Collider3D { }"] if solid else []), pos=pos, scale=scale, rot=rot, parent=parent)
    lean = d.lean
    yield s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 58 farPlane 400 bloomStrength 0.25 }", s.script("follow", distance=6, height=1.6, speed=0.12), pos=at(6, 14, 4), rot=look(25, -12))
    yield s.entity("Desert", f"  Terrain3D {{ asset {s.asset('Terrain/desert.terrain')} size {vec(d.SIDE, d.SIDE)} height {num(h.UP)} depth {num(h.DOWN)} layers [ {layer('Sand', 'sand', 5, 0.95)} {layer('Dust', 'dust', 6, 0.95)} {layer('Rock', 'rock', 10, 0.85)} {layer('Gravel', 'gravel', 3, 0.9)} ] blend 0.3 variation 0.16 }}",
                   "  Collider3D { shape Terrain friction 0.8 }")
    yield s.entity("Game", s.script("game"))
    yield s.entity("Sun", "  Light { color (1 0.9 0.74) intensity 3.4 shadowDistance 90 }", rot=aim((-0.5, -0.8, -0.35)))
    yield s.entity("Sky", "  Environment3D { skyTop (0.2 0.42 0.72) skyHorizon (0.82 0.8 0.72) skyGround (0.6 0.46 0.34) clouds 0.16 ambientSky (0.55 0.62 0.72) ambientGround (0.5 0.38 0.27) ambientStrength 0.95 fogColor (0.84 0.76 0.63) fogDensity 0.004 fogOnEffects true sunGlow 0.5 }")
    yield s.entity("Post Processing", "  PostProcessing3D { ambientOcclusion 0.7 contrast 1.04 saturation 1.06 vignette 0.18 }")
    yield s.entity("Wind", f"  AudioSource {{ clip {s.asset('Sounds/wind.wav')} volume 0.12 loop true playOnStart true }}")

    # The well, with a roof.
    yield s.entity("Well", pos=at(0, 0))
    for i in range(12):
        a = math.radians(i * 30)
        yield part(f"Well Stone {i + 1}", "Well", "Cube", STONE, (math.sin(a) * 1.25, 0.4, math.cos(a) * 1.25), (0.68, 0.9, 0.34), turn(UP, i * 30), solid=True)
    yield part("Well Water", "Well", "Cylinder", (0.1, 0.35, 0.5, 0.08, 0), (0, 0.3, 0), (2.2, 0.1, 2.2))
    for x in (-1.35, 1.35):
        yield part(f"Well Post {'1' if x < 0 else '2'}", "Well", "Cube", WOOD, (x, 1.5, 0), (0.16, 3, 0.16))
    yield part("Well Beam", "Well", "Cylinder", WOOD, (0, 2.3, 0), (0.12, 2.8, 0.12), turn((0, 0, 1), 90))
    for z, tilt in ((-0.62, -32), (0.62, 32)):
        yield part(f"Well Roof {'1' if z < 0 else '2'}", "Well", "Cube", RED, (0, 3.05, z), (3.4, 0.08, 1.5), turn((1, 0, 0), tilt))

    # The tents, open at the sides: Omar's with his goods, Zuri's with a rug.
    for i, (x, z) in enumerate(TENTS, 1):
        yield s.entity(f"Tent {i}", pos=at(x, z))
        cloth = RED if i == 1 else CLOTH
        yield part(f"Tent {i} Roof", f"Tent {i}", "Cone", cloth, (0, 3.3, 0), (7.4, 1.9, 7.4))
        # The rug lies as the ground does, a little above where it's highest.
        rise = [(at(x + 2.4 * dx, z + 2.4 * dz)[1] - at(x - 2.4 * dx, z - 2.4 * dz)[1]) / 4.8 for dx, dz in ((1, 0), (0, 1))]
        around = [(math.sin(a) * r, math.cos(a) * r) for r in (0, 1.2, 2.4) for a in (k * math.pi / 8 for k in range(16))]
        up = max(at(x + dx, z + dz)[1] - at(x, z)[1] - rise[0] * dx - rise[1] * dz for dx, dz in around)
        steep = math.hypot(*rise)
        yield part(f"Tent {i} Rug", f"Tent {i}", "Cylinder", CLOTH if i == 1 else RED, (0, up, 0), (5, 0.06, 5), turn((rise[1] / steep, 0, -rise[0] / steep), -math.degrees(math.atan(steep))) if steep > 1e-3 else turn(UP, 0))
        for k in range(6):
            a = math.radians(k * 60 + 30)
            yield part(f"Tent {i} Pole {k + 1}", f"Tent {i}", "Cylinder", WOOD, (math.sin(a) * 3, 1.3, math.cos(a) * 3), (0.12, 2.9, 0.12))
    yield part("Counter", "Tent 1", "Cube", WOOD, (1.9, 0.5, -1.9), (2.6, 1, 0.7), turn(UP, 45), solid=True)
    for i, (look_, kind) in enumerate((((0.3, 0.75, 0.9, 0.2, 0), "Cylinder"), ((0.75, 0.45, 0.2, 0.3, 0), "Cylinder"), ((0.9, 0.85, 0.6, 0.9, 0), "Cone"))):
        yield part(f"Goods {i + 1}", "Tent 1", kind, look_, (1.3 + i * 0.6, 1.2, -1.3 - i * 0.6), (0.26, 0.4, 0.26) if kind == "Cylinder" else (0.6, 0.25, 0.6))
    for i, (x, z) in enumerate([(-11.4, 1), (-12.4, 2.2), (12.4, 4.4), (-12.6, 8.6), (5.5, -5.6), (6.6, -5)], 1):
        yield s.entity(f"Crate {i}", mesh("Cube", WOOD), "  Collider3D { }", pos=at(x, z, 0.4), rot=turn(UP, i * 37 % 60), scale=(0.9, 0.9, 0.9))
    # Palms.
    for i, (x, z) in enumerate([(-4.6, -5.2), (3.6, 8.8), (-6, 11), (15, 13), (-16, -3), (9.5, -8)], 1):
        high = 4.2 + i * 37 % 5 * 0.35
        yield s.entity(f"Palm {i}", mesh("Cylinder", WOOD), "  Collider3D { shape Capsule radius 0.5 height 1 }", pos=at(x, z, high / 2 - 0.1), rot=lean(i * 2.1, 5), scale=(0.3, high, 0.3))
        for k in range(7):
            a = k * 6.2831853 / 7 + i
            yield s.entity(f"Palm {i} Leaf {k + 1}", mesh("Sphere", (0.2, 0.4 + k % 2 * 0.06, 0.13, 0.9, 0)), pos=at(x + math.sin(i * 2.1) * high * 0.045 + math.sin(a) * 1.05, z + math.cos(i * 2.1) * high * 0.045 + math.cos(a) * 1.05, high - 0.25),
                           rot=lean(a, 112), scale=(0.62, 2.5, 0.1))

    # The people.
    for name, ((x, z), way, color) in PEOPLE.items():
        yield s.entity(name, "  Collider3D { shape Capsule radius 0.35 height 1.8 offset (0 0.9 0) }", pos=at(x, z), rot=turn(UP, way), tag="Person")
        yield s.entity(f"{name} Look", explorer(color, "Idle"), rot=turn(UP, 180), parent=name)
    x, _, z = at(4, 11)
    yield s.entity("Explorer", "  Collider3D { shape Capsule radius 0.32 height 1.8 offset (0 0.9 0) friction 0 }", "  CharacterController3D { maxSlope 52 gravityScale 1.6 }",
                   scripts(("Scripts/explorer.lua", {}), (STATS_LUA, {}), (ABILITIES_LUA, {"knows_all": False}), ("Packages/ayana.items/Scripts/inventory.lua", {"starts_with": "coin 4, flask 1"}),
                           ("Packages/ayana.quests/Scripts/quests.lua", {}), ("Packages/ayana.dialogue/Scripts/dialogue.lua", {})), pos=at(x, z, 0.1), rot=turn(UP, 15), tag="Player")
    yield s.entity("Look", explorer(), rot=turn(UP, 180), parent="Explorer")

    # The water skins, each under a blue light.
    for i, (x, z) in enumerate(SKINS, 1):
        yield s.entity(f"Skin {i}", mesh("Sphere", (0.3, 0.42, 0.7, 0.6, 0)), "  Light { kind Point color (0.4 0.7 1) intensity 5 range 5 shadows false }",
                       scripts(("Packages/ayana.items/Scripts/pickup.lua", {"item": "skin", "by_touch": False})), pos=at(x, z, 0.35), scale=(0.7, 0.5, 0.45), tag="Skin")
        yield s.entity(f"Skin {i} Beam", mesh("Cylinder", "beam", castShadows="false"), pos=(0, 24, 0), scale=(0.2, 90, 0.32), parent=f"Skin {i}")

    # The tower and its beacon.
    yield s.entity("Tower", pos=at(*TOWER))
    for i in range(10):
        a, high = math.radians(i * 36), (4.6, 3.4, 5.2, 2.1, 4.9, 5.4, 1.2, 0.8, 3.9, 5)[i]
        yield part(f"Tower Wall {i + 1}", "Tower", "Cube", STONE, (math.sin(a) * 3, high / 2 - 0.2, math.cos(a) * 3), (1.9, high, 0.6), turn(UP, i * 36), solid=i not in (6, 7))
    yield s.entity("Beacon", mesh("Cylinder", IRON), "  Collider3D { shape Capsule radius 0.5 height 1 }", pos=(0, 0.6, 0), scale=(1.1, 1.2, 1.1), parent="Tower")
    yield s.entity("Beacon Fire", "  Light { kind Point color (1 0.6 0.25) intensity 160 range 30 shadows false }",
                   "  ParticleEmitter3D { rate 90 maxParticles 300 shape Sphere spawnSize (0.5 0.2 0.5) lifetime (0.7 1.5) speed (2.5 5) direction (0 1 0) spread 12 startColor (1 0.62 0.2 0.9) endColor (0.9 0.15 0.04 0) startSize 0.7 endSize 0.15 blend Additive }",
                   pos=(0, 1.6, 0), parent="Tower", active=False)
    yield s.entity("Beacon Beam", mesh("Cylinder", "fire", castShadows="false"), pos=(0, 50, 0), scale=(0.7, 100, 0.7), parent="Beacon Fire")

    # The caravan, far away until it has seen the beacon.
    yield s.entity("Caravan", s.script("caravan"))
    for i in range(1, 4):
        w = f"Wagon {i}"
        yield s.entity(w, pos=at(*ROAD[0]), parent="Caravan", active=False)
        yield part(f"{w} Bed", w, "Cube", WOOD, (0, 0.9, 0), (1.7, 0.25, 3.2))
        yield part(f"{w} Cover", w, "Cylinder", (CLOTH, RED, CLOTH)[i - 1], (0, 1.55, 0), (1.8, 2.9, 1.9), turn((1, 0, 0), 90))
        for k, (x, z) in enumerate(((-0.95, -1), (0.95, -1), (-0.95, 1), (0.95, 1)), 1):
            yield part(f"{w} Wheel {k}", w, "Cylinder", IRON, (x, 0.5, z), (1, 0.12, 1), turn((0, 0, 1), 90))
        yield s.entity(f"{w} Lamp", mesh("Sphere", "fire"), "  Light { kind Point color (1 0.7 0.35) intensity 6 range 8 shadows false }", pos=(0, 2, -1.9), scale=(0.2, 0.2, 0.2), parent=w)

    # Stones.
    rng, n, clear = random.Random(9), 0, SKINS + TENTS + ROAD + [TOWER]
    while n < 80:
        x, z = rng.uniform(-90, 90), rng.uniform(-90, 90)
        if min(math.sqrt((x - a) ** 2 + (z - b) ** 2) for a, b in clear) < 6 or x * x + z * z < 300 or abs(x) < 3 and z < 0:
            continue
        n += 1
        size, tone = rng.uniform(0.3, 1.5), rng.uniform(0.8, 1.15)
        yield s.entity(f"Stone {n}", mesh("Sphere", (0.45 * tone, 0.3 * tone, 0.21 * tone, 0.95, 0)), pos=at(x, z, size * 0.1), rot=lean(rng.uniform(0, 6.28), rng.uniform(-25, 25)),
                       scale=(size * rng.uniform(1, 1.6), size * 0.75, size))
    yield from interface()


def interface():
    whole, top = "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }", (0.5, 0)

    def image(color) -> str:
        return f"  UiImage {{ color {vec(*color)} }}"

    def key(name, *more) -> str:
        return words(WORDS[name][0], *more).replace("UiText { ", f'UiText {{ key "{name}" ')

    def button(name, text, y, parent, function):
        yield s.entity(name, rect((0, y), (340, 48), top, top), image(LIGHT), f'  UiButton {{ hoverColor (1.4 1.4 1.4 1) focusedColor (1.4 1.4 1.4 1) onClick {{ target {s.guid("Game")} method "{function}" }} }}', parent=parent)
        yield s.entity(f"{name} Label", whole, key(text, 19), parent=name)

    def bar(name, label, y, color):
        yield s.entity(f"{name} Label", rect((24, y), (200, 22), (0, 1), (0, 1)), key(label, 15, "Left"), parent="Bars")
        yield s.entity(f"{name} Back", rect((24, y + 18), (220, 12), (0, 1), (0, 1)), image((0, 0, 0, 0.5)), parent="Bars")
        yield s.entity(name, whole.replace("size (0 0)", "size (-4 -4)"), f"  UiProgressBar {{ value 1 fill {s.guid(name + ' Fill')} }}", parent=f"{name} Back")
        yield s.entity(f"{name} Fill", whole, image(color), parent=name)
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }")
    yield s.entity("Play", whole, parent="Interface", active=False)
    yield s.entity("Quests", rect((24, 20), (460, 220), (0, 0), (0, 0)), words("", 17, "Left").replace("verticalAlign Middle", "verticalAlign Top"), parent="Play")
    yield s.entity("Say", rect((0, 90), (900, 40), top, top), words("", 23, "Center", GOLD), parent="Play")
    yield s.entity("Hint", rect((0, -90), (900, 40), (0.5, 1), (0.5, 1)), words("", 21), parent="Play")
    yield s.entity("Bars", whole, parent="Play")
    yield from bar("Water", "hud.water", -84, BLUE)
    yield from bar("Breath", "hud.stamina", -42, (0.7, 0.9, 0.45, 1))
    yield s.entity("Keys", rect((-24, -20), (760, 28), (1, 1), (1, 1)), words("", 14, "Right", (1, 1, 1, 0.75)), parent="Bars")
    yield s.entity("Menu", rect((0, 0), (460, 380)), image(INK), parent="Interface")
    yield s.entity("Title", rect((0, 26), (420, 52), top, top), words("Caravan", 40, "Center", GOLD), parent="Menu")
    yield s.entity("Menu About", rect((0, 84), (420, 60), top, top), key("menu.about", 16), parent="Menu")
    yield from button("Go On", "menu.go_on", 162, "Menu", "go_on")
    yield from button("Begin", "menu.new", 222, "Menu", "begin")
    yield from button("Language", "menu.language", 300, "Menu", "other_language")
    yield s.entity("End", rect((0, 0), (460, 220)), image(INK), parent="Interface", active=False)
    yield s.entity("End Title", rect((0, 26), (420, 44), top, top), key("end.title", 28, "Center", GOLD), parent="End")
    yield s.entity("End Text", rect((0, 76), (420, 30), top, top), key("end.text", 16), parent="End")
    yield from button("Stay", "menu.stay", 136, "End", "stay")


def packages() -> None:
    """The four packages as they are in packages/, and nothing else: what installing them from there gives."""
    for name in ("ayana.stats", "ayana.items", "ayana.quests", "ayana.dialogue"):
        for folder, _, files in os.walk(os.path.join(ROOT, "packages", name)):
            for file in sorted(files):
                full = os.path.join(folder, file)
                with open(full, "rb") as fh:
                    s.write("Packages/" + os.path.relpath(full, os.path.join(ROOT, "packages")).replace(os.sep, "/"), fh.read())


def main() -> None:
    heights, layers = d.desert()
    d.pictures()
    s.file("Terrain/desert.terrain", h.terrain_file(heights, layers))
    talks, english, portuguese = keyed()
    for name, text in talks.items():
        s.file(f"Talks/{name}.txt", text)
    for code, strings in (("en", english), ("pt", portuguese)):
        s.file(f"Localization/{code}.strings", "".join(f"{k} = {v}\n" for k, v in strings.items()))
    for name, data in (("items", ITEMS), ("stats", STATS), ("abilities", ABILITIES), ("quests", QUESTS)):
        s.file(f"Data/{name}.json", json.dumps(data, indent=2, sort_keys=True) + "\n")
    spots = {"shade": ", ".join(f"vec({x}, {r}, {z})" for x, z, r in [(x, z, 3.7) for x, z in TENTS] + [(*TOWER, 3.2)]), "tower": f"{TOWER[0]}, 0, {TOWER[1]}",
             "road": ", ".join(f"vec({x}, 0, {z})" for x, z in ROAD)}
    for name, text in (("game", GAME), ("caravan", CARAVAN)):
        s.file(f"Scripts/{name}.lua", text % spots)
    for name, text in (("explorer", EXPLORER), ("follow", FOLLOW)):
        s.file(f"Scripts/{name}.lua", text)
    for name, glow, much in (("beam", "0.3 0.6 1", 1.2), ("fire", "1 0.6 0.25", 4)):
        s.file(f"Materials/{name}.material", f"base_color = {glow}\nroughness = 0.5\nemissive = {glow}\nemissive_strength = {num(much)}\n" + ("blend = additive\nopacity = 0.35\n" if name == "beam" else ""))
    s.file("Sounds/wind.wav", t.rush(3, 6, 0.004, 0.05, lambda at: 0.72 + 0.28 * math.sin(6.2831853 * at) * math.sin(12.5663706 * at)))
    s.file("Sounds/take.wav", d.notes((440, 660), 0.4, 0.07))
    s.file("Sounds/done.wav", d.notes((392, 523.25, 783.99), 0.9, 0.09))
    s.font()
    s.write("Assets/Models/Explorer.glb.meta", f"ayana-meta 1\nguid {s.guid('asset', 'Models/Explorer.glb')}\n")
    packages()
    s.scene(*scene(heights))
    s.project("language = en\naction.use = button: e, pad_x\naction.dash = button: shift, pad_a\naction.cloak = button: q, pad_y\naction.bag = button: tab, pad_back\n")


if __name__ == "__main__":
    main()
