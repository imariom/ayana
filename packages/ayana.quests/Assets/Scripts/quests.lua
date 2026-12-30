-- What the player has been asked to do. The quests are in a file of the project:
--   { "water": { "name": "Water for the well", "after": ["welcome"], "steps": [
--       { "text": "Find 3 water skins", "have": "skin", "count": 3 },
--       { "text": "Bring them to Mira", "on": "talked:Mira", "take": { "skin": 3 } } ],
--     "gives": { "coin": 5 } } }
-- A step is done when an event has come (`on`, `count` times, from `from`: an object's name or tag, or a value), when so many of an item are
-- there (`have`: with the package Inventory and Items), or when a script calls advance("water").
-- Events, with this object: "quests" when anything changed, "quest_started:water", "quest_step:water", "quest_done:water", "quest_failed:water".
properties = { file = "Data/quests.json" }

local me = nil
local all = {}
local now = {} -- by id: { state, step, count }

local function known(id) return all[id] or error("There's no quest '" .. tostring(id) .. "' in " .. properties.file, 3) end
local function bag() return me:script("inventory") end

local function tell(what, id)
    events.emit(what .. ":" .. id, me)
    events.emit("quests", me)
end

local check

local function next_step(id)
    local q, at = all[id], now[id]
    local step, b = q.steps[at.step], bag()
    if at.busy then return false end -- taking its items is what brought us here again
    for item, n in step.take or {} do
        if not b or not b.has(item, n) then return false end -- they've gone meanwhile
    end
    at.busy = true
    for item, n in step.take or {} do b.remove(item, n) end
    at.busy = nil
    at.step += 1
    at.count = 0
    if at.step <= #q.steps then
        tell("quest_step", id)
        check(id)
        return true
    end
    at.state = "done"
    for item, n in q.gives or {} do
        if b then b.add(item, n) end
    end
    tell("quest_done", id)
    if q.next then start(q.next) end
    return true
end

function check(id) -- those that wait for items
    local at = now[id]
    if not at or at.state ~= "active" then return end
    local step, b = all[id].steps[at.step], bag()
    if step.have and b and b.has(step.have, step.count or 1) then next_step(id) end
end

local function heard(name, value)
    for id, at in table.clone(now) do
        local step = at.state == "active" and all[id].steps[at.step]
        if step and step.on == name then
            local from = step.from
            local right = from == nil or value == from or (type(value) == "userdata" and value.exists and (value.name == from or value.tag == from))
            if right then
                at.count += 1
                if at.count >= (step.count or 1) then
                    if not next_step(id) then at.count -= 1 end
                else
                    events.emit("quests", me)
                end
            end
        end
    end
end

function on_enable(self)
    if me then return end
    me = self
    all = json.decode(assets.read_text(properties.file))
    local names = {}
    for id, q in all do
        for i, step in q.steps do
            if step.on and not names[step.on] then
                local name = step.on
                names[name] = true
                events.on(name, function(value) heard(name, value) end)
            end
        end
    end
    events.on("inventory", function(who)
        if who == me then
            for id in table.clone(now) do check(id) end
        end
    end)
end

-- "new", "active", "done" or "failed".
function state(id)
    known(id)
    return if now[id] then now[id].state else "new"
end

function is(id, what) return state(id) == what end

-- Whether it can be started: it wasn't yet, and those before it are done.
function open(id)
    if state(id) ~= "new" then return false end
    for _, before in all[id].after or {} do
        if state(before) ~= "done" then return false end
    end
    return true
end

function start(id)
    if not open(id) then return false end
    now[id] = { state = "active", step = 1, count = 0 }
    tell("quest_started", id)
    check(id)
    return true
end

-- The step it's on is done, whatever it waits for.
function advance(id)
    if state(id) ~= "active" then return false end
    return next_step(id)
end

function fail(id)
    if state(id) ~= "active" then return false end
    now[id].state = "failed"
    tell("quest_failed", id)
    return true
end

function about(id) return all[id] end

-- What to do now, how much of it is done and how much it takes: "Find 3 water skins", 1, 3
function step(id)
    if state(id) ~= "active" then return nil end
    local s = all[id].steps[now[id].step]
    local want = s.count or 1
    return s.text or "", if s.have then math.min(if bag() then bag().count(s.have) else 0, want) else now[id].count, want
end

-- The ids of those that are "active" (or "done", ...), by name.
function list(what)
    local out = {}
    for id, at in now do
        if at.state == (what or "active") then table.insert(out, id) end
    end
    table.sort(out)
    return out
end

-- For a save file: json.encode(quests.saved()), and quests.restore(json.decode(text)).
function saved() 
    local out = {}
    for id, at in now do out[id] = { state = at.state, step = at.step, count = at.count } end
    return out
end

function restore(from)
    now = {}
    for id, at in from do
        if all[id] and (at.state ~= "active" or all[id].steps[at.step]) then now[id] = { state = at.state, step = at.step, count = at.count } end
    end
    events.emit("quests", me)
end
