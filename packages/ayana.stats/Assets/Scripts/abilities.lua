-- What a character can do that costs something or has to cool down, from a file of the project:
--   { "dash": { "cost": { "stamina": 20 }, "cooldown": 2, "self": { "speed": { "times": 3, "seconds": 0.3 } } },
--     "sting": { "cost": { "mana": 5 }, "cooldown": 1, "range": 8, "target": { "health": -12 } } }
-- `self` and `target` are what it does to stats, as stats.apply takes it. The rest is yours: listen to "ability:dash", which comes with this object.
-- Other scripts: local ok, why = self:script("abilities").use("sting", enemy)
properties = {
    file = "Data/abilities.json",
    knows_all = true, -- off: only what `learn` has taught
}

local me = nil
local all, known, ready = {}, {}, {}
local clock, aimed = 0, nil

local function stats_of(object) return object and object.exists and object:script("stats") or nil end

function on_enable(self)
    if me then return end
    me = self
    all = json.decode(assets.read_text(properties.file))
end

function on_update(self, dt) clock += dt end

function learn(name)
    if not all[name] then error("There's no ability '" .. tostring(name) .. "' in " .. properties.file, 2) end
    known[name] = true
end

function knows(name) return all[name] ~= nil and (properties.knows_all or known[name] == true) end

-- What the file says of it: its name, cost and so on, and what you added there.
function about(name) return all[name] end

-- Seconds until it can be used again.
function cooling(name) return math.max((ready[name] or 0) - clock, 0) end

-- Whether it can be used now. If not, also why: "unknown", "cooling", "no target", "too far", or the stat there's too little of.
function can(name, target)
    local a = all[name]
    if not knows(name) then return false, "unknown" end
    if cooling(name) > 0 then return false, "cooling" end
    local mine = stats_of(me)
    for stat, amount in a.cost or {} do
        if not mine or not mine.has(stat) or mine.get(stat) < amount then return false, stat end
    end
    if a.target or a.range then
        if not target or not target.exists then return false, "no target" end
        if a.range and vector.magnitude(target.position - me.position) > a.range then return false, "too far" end
    end
    return true
end

function use(name, target)
    local ok, why = can(name, target)
    if not ok then return false, why end
    local a, mine, theirs = all[name], stats_of(me), stats_of(target)
    for stat, amount in a.cost or {} do mine.add(stat, -amount) end
    ready[name] = clock + (a.cooldown or 0)
    if a.self and mine then mine.apply(a.self) end
    if a.target and theirs then theirs.apply(a.target) end
    aimed = target
    events.emit("ability:" .. name, me)
    return true
end

-- Whom the last one was used on, for those who hear "ability:<name>".
function target() return if aimed and aimed.exists then aimed else nil end

-- For a save file: what it has learned.
function saved()
    local list = {}
    for name in known do table.insert(list, name) end
    table.sort(list)
    return list
end

function restore(list)
    for _, name in list do
        if all[name] then known[name] = true end
    end
end
