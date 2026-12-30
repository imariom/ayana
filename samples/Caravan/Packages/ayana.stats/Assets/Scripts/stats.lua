-- A character's numbers: health, stamina, speed. They're read from a file of the project:
--   { "health": { "max": 100 }, "stamina": { "max": 50, "regen": 8, "wait": 1 }, "speed": 4 }
-- One with a max is spent and filled again. One without is a plain number. `modify` changes the max of the first kind, and the number of the second.
-- Other scripts: local stats = self:script("stats"); stats.add("health", -10)
-- Events, with this object: "stat:health" when it changed, "stat_empty:health" when it's 0.
properties = { file = "Data/stats.json" }

local me = nil
local all = {}      -- by name: { value, max, regen, wait, rested }
local changes = {}  -- by number: { name, plus, times, left }
local flows = {}    -- { name, rate, left }
local number = 0

local function known(name)
    return all[name] or error("There's no stat '" .. tostring(name) .. "' in " .. properties.file, 3)
end

local function changed(base, name)
    local plus, times = 0, 1
    for _, c in changes do
        if c.name == name then
            plus += c.plus
            times *= c.times
        end
    end
    return math.max((base + plus) * times, 0)
end

local function tell(name)
    events.emit("stat:" .. name, me)
    local s = all[name]
    if s.max and s.value <= 0 then events.emit("stat_empty:" .. name, me) end
end

function on_enable(self)
    if me then return end
    me = self
    for name, said in json.decode(assets.read_text(properties.file)) do
        if type(said) == "number" then said = { value = said } end
        all[name] = { value = said.value or said.max or 0, max = said.max, regen = said.regen or 0, wait = said.wait or 0, rested = 0 }
    end
end

function has(name) return all[name] ~= nil end

-- What it is now, with everything that changes it.
function get(name)
    local s = known(name)
    return if s.max then s.value else changed(s.value, name)
end

-- The most it can be; nil for a plain number.
function max(name)
    local s = known(name)
    return if s.max then changed(s.max, name) else nil
end

-- 0 to 1, for a bar.
function part(name)
    local most = max(name)
    return if most and most > 0 then get(name) / most else 0
end

function set(name, value)
    local s = known(name)
    if s.max then value = math.clamp(value, 0, max(name)) end
    if value == s.value then return end
    if value < s.value then s.rested = 0 end
    s.value = value
    tell(name)
end

-- More, or less when it's below 0. Gives back how much it really was.
function add(name, amount)
    local before = known(name).value
    set(name, before + amount)
    return known(name).value - before
end

-- Changes it until it's taken back, or for some seconds: modify("speed", { times = 1.5, seconds = 3 }). `plus` comes before `times`.
-- Gives a number for unmodify.
function modify(name, change)
    local s = known(name)
    number += 1
    changes[number] = { name = name, plus = change.plus or 0, times = change.times or 1, left = change.seconds }
    if s.max then s.value = math.min(s.value, max(name)) end
    tell(name)
    return number
end

function unmodify(which)
    local c = changes[which]
    if not c then return false end
    changes[which] = nil
    local s = all[c.name]
    if s.max then s.value = math.min(s.value, max(c.name)) end
    tell(c.name)
    return true
end

-- An amount spread over some seconds: poison is flow("health", -20, 5).
function flow(name, amount, seconds)
    known(name)
    table.insert(flows, { name = name, rate = amount / seconds, left = seconds })
end

-- What an ability, a potion or a trap does, as files say it: { "health": -10, "speed": { "times": 0.5, "seconds": 3 }, "stamina": { "amount": 20, "over": 4 } }
function apply(effects)
    for name, e in effects do
        if type(e) == "number" then add(name, e)
        elseif e.over then flow(name, e.amount or 0, e.over)
        elseif e.times or e.plus then modify(name, e)
        else add(name, e.amount or 0) end
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    for i = #flows, 1, -1 do
        local f = flows[i]
        local now = math.min(dt, f.left)
        f.left -= now
        add(f.name, f.rate * now)
        if f.left <= 0 then table.remove(flows, i) end
    end
    local over = {}
    for which, c in changes do
        if c.left then
            c.left -= dt
            if c.left <= 0 then table.insert(over, which) end
        end
    end
    for _, which in over do unmodify(which) end
    for name, s in all do
        s.rested += dt
        if s.max and s.regen ~= 0 and s.rested > s.wait then
            local value = math.clamp(s.value + s.regen * dt, 0, max(name))
            if value ~= s.value then
                s.value = value
                tell(name)
            end
        end
    end
end

-- For a save file: json.encode(stats.saved()), and stats.restore(json.decode(text)). What was changed for a while isn't in it.
function saved()
    local out = {}
    for name, s in all do out[name] = s.value end
    return out
end

function restore(from)
    for name, value in from do
        if all[name] then set(name, value) end
    end
end
