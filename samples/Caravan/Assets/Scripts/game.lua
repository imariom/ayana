-- What this game does with the packages: who's near, the sun, the screen, and saving.
local PLACES = { vec(-8.2, 3.7, 4.4), vec(8, 3.7, 5.6), vec(0, 3.2, -62) } -- where there's shade
local TOWER = vec(0, 0, -62)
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
        table.insert(lines, text.get(quests.about(id).name) .. "\n   " .. text.get(step) .. (if want > 1 then `  {is}/{want}` else ""))
    end
    ui.set_text("Quests", table.concat(lines, "\n"))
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
