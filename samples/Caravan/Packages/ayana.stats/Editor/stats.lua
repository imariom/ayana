-- In the Inspector, under the scripts of this package: what their file says, to change it here or to begin one.
local STATS, ABILITIES = "Packages/ayana.stats/Scripts/stats.lua", "Packages/ayana.stats/Scripts/abilities.lua"
local new_name = ""

local function read(path)
    if not assets.exists(path) then return nil end
    local ok, said = pcall(function() return json.decode(assets.read_text(path)) end)
    if ok and type(said) == "table" then return said end
    return nil, "This file can't be read: it isn't JSON."
end

local function names_of(said)
    local list = {}
    for name in said do table.insert(list, name) end
    table.sort(list)
    return list
end

local function file_of(object, script) return editor.property(object, script, "file") end

local function begin(ui, path, first)
    ui.note("There's no " .. path .. " yet.")
    if ui.button("Create it", { icon = "file-code" }) then editor.write(path, json.encode(first, true) .. "\n") end
end

editor.inspector { title = "Its Numbers", icon = "activity", script = STATS, draw = function(ui, object)
    local path = file_of(object, STATS)
    local said, wrong = read(path)
    if wrong then return ui.note(wrong) end
    if not said then return begin(ui, path, { health = { max = 100 }, stamina = { max = 50, regen = 10, wait = 1 }, speed = 4 }) end
    local changed = nil
    for _, name in names_of(said) do
        local s = said[name]
        local plain = type(s) == "number"
        local value, new = ui.number(name, if plain then s else s.max or s.value or 0,
            { min = 0, max = 100000, step = 1, tip = if plain or not s.max then "A plain number" else "The most it can be. It begins with " .. (s.value or s.max) })
        if new then
            if plain then said[name] = value elseif s.max then s.max = value else s.value = value end
            changed = name
        end
    end
    new_name = ui.field("New one", new_name, { tip = "Its name, as scripts will say it" })
    ui.row(2)
    local free = new_name:match("^[%a_][%w_]*$") and said[new_name] == nil
    if ui.button("Add, with a max", { disabled = not free, tip = "Like health: it's spent and filled again" }) then
        said[new_name] = { max = 100 }
        changed, new_name = new_name, ""
    end
    if ui.button("Add a number", { disabled = not free, tip = "Like speed" }) then
        said[new_name] = 1
        changed, new_name = new_name, ""
    end
    if changed then editor.write(path, json.encode(said, true) .. "\n") end
    ui.note("Everyone whose stats script has this file shares these.")
end }

editor.inspector { title = "Its Abilities", icon = "sparkles", script = ABILITIES, draw = function(ui, object)
    local path = file_of(object, ABILITIES)
    local said, wrong = read(path)
    if wrong then return ui.note(wrong) end
    if not said then return begin(ui, path, { dash = { cost = { stamina = 20 }, cooldown = 2, self = { speed = { times = 3, seconds = 0.3 } } } }) end
    local stats = read(file_of(object, STATS) or "") or {}
    local changed = false
    for _, name in names_of(said) do
        local a = said[name]
        ui.heading(name)
        local value, new = ui.number("Cooldown", a.cooldown or 0, { min = 0, max = 60, step = 0.1, tip = "Seconds until it can be used again" })
        if new then a.cooldown, changed = value, true end
        for _, stat in names_of(a.cost or {}) do
            value, new = ui.number("Costs " .. stat, a.cost[stat], { min = 0, max = 100000, step = 1 })
            if new then a.cost[stat], changed = value, true end
            if next(stats) and stats[stat] == nil then ui.note("Its stats have no " .. stat .. ", so it can never be used.") end
        end
    end
    if changed then editor.write(path, json.encode(said, true) .. "\n") end
    ui.note("What it does is in the file: open it from Assets.")
end }
