-- Conversations, on the player's object. Each is a text file of the project:
--   == start
--   ? quest.water is done -> thanks
--   Mira: The well is dry, {name}.
--   * I'll find water. -> yes
--   * [item.coin >= 5] Here are 5 coins, buy some. -> paid
--   * Goodbye.
--
--   == yes
--   ! start water
--   Mira: Thank you!
-- A line is said by who's before the colon. `*` is something to answer, `[...]` when it can be. `?` goes elsewhere when it's so. `!` does something.
-- `-> end`, or the end of a part, ends it. Lines that end with a key, "@mira.start.1", are translated: the key is looked up in the project's .strings.
-- What it can ask: item.<id>, quest.<id>, stat.<name>, and values of its own. What it can do: set, add, give, take, start, advance, fail, and
-- `! do ring` for the rest: scripts hear "dialogue_do:ring", with this object.
-- Other scripts: self:script("dialogue").start("Talks/mira.txt", mira), then line(), choices(), go_on() and choose(1). Prefabs/Talk.prefab does that.
-- Events, with this object: "dialogue" when there's something new to show, or when it's over; "talked:Mira" when it's over.
local me = nil
local files = {}
local values = {}
local talk = nil -- { file, parts, with, name, part, at, line, choices }

local function trim(s) return (s:match("^%s*(.-)%s*$")) end

local function read(path)
    if files[path] then return files[path] end
    local parts, part, number = {}, nil, 0
    local function wrong(why) error(`{path}:{number}: {why}`, 0) end
    local function to(s) -- "text -> part"
        local before, where = s:match("^(.-)%s*%->%s*([%w_]+)$")
        if not before and s:find("->", 1, true) then wrong("after -> comes the name of a part") end
        return before or s, where
    end
    for raw in (assets.read_text(path) .. "\n"):gmatch("(.-)\r?\n") do
        number += 1
        local s = trim(raw)
        local first, rest = s:sub(1, 1), trim(s:sub(2))
        if s == "" or first == "#" then continue end
        local name = s:match("^==%s*([%w_]+)$")
        if name then
            if parts[name] then wrong("there are two parts named " .. name) end
            part = {}
            parts[name] = part
            continue
        end
        if not part then wrong("a part begins with == and its name") end
        local step = { number = number }
        if first == "*" then
            local needs, what = rest:match("^%[(.-)%]%s*(.*)$")
            step.needs = needs
            step.choice, step.to = to(what or rest)
        elseif first == "?" then
            step.asks, step.to = to(rest)
            if not step.to then wrong("? needs a part to go to, after ->") end
        elseif first == "!" then
            step.does = rest
        elseif s:sub(1, 2) == "->" then
            step.to = select(2, to(s))
        else
            local who, what = s:match("^([^:]+):%s+(.+)$")
            if not who then wrong("a line is \"Name: what they say\"") end
            step.who, step.says = who, what
        end
        local said = step.says or step.choice
        local words, key = (said or ""):match("^(.-)%s*@([%w_%.%-]+)$")
        if key then
            step.key = key
            if step.says then step.says = words else step.choice = words end
        end
        table.insert(part, step)
    end
    for name, list in parts do
        for _, step in list do
            number = step.number
            if step.to and step.to ~= "end" and not parts[step.to] then wrong("there's no part named " .. step.to) end
        end
    end
    if not parts.start then number = 1 wrong("one part has to be named start") end
    files[path] = parts
    return parts
end

-- What a name in a file stands for.
local function value_of(name)
    local kind, id = name:match("^(%w+)%.(.+)$")
    local quests, bag, stats = me:script("quests"), me:script("inventory"), me:script("stats")
    if kind == "quest" then return if quests then quests.state(id) else "new" end
    if kind == "item" then return if bag then bag.count(id) else 0 end
    if kind == "stat" then return if stats and stats.has(id) then stats.get(id) else 0 end
    if name == "true" or name == "false" then return name == "true" end
    return values[name]
end

local function literal(s)
    if s == "true" then return true elseif s == "false" then return false end
    return tonumber(s) or s
end

-- "item.coin >= 5", "met", "not met", and several with "and".
local function is_so(asks)
    for one in (asks .. " and "):gmatch("(.-)%s+and%s+") do
        one = trim(one)
        local no = one:match("^not%s+(.+)$")
        local name, how, want = (no or one):match("^(%S+)%s+(%S+)%s+(.+)$")
        local so
        if name then
            local is, wanted = value_of(name), literal(want)
            if how == "is" or how == "=" then so = is == wanted
            elseif how == "!=" then so = is ~= wanted
            else
                local a, b = tonumber(is) or 0, tonumber(wanted)
                if not b then error(`"{one}": {want} isn't a number`, 0) end
                if how == ">=" then so = a >= b
                elseif how == ">" then so = a > b
                elseif how == "<=" then so = a <= b
                elseif how == "<" then so = a < b
                else error(`"{one}": it can't be compared with {how}`, 0) end
            end
        else
            local is = value_of(no or one)
            so = is ~= nil and is ~= false and is ~= 0
        end
        if no then so = not so end
        if not so then return false end
    end
    return true
end

local function act(does)
    local words = {}
    for w in does:gmatch("%S+") do table.insert(words, w) end
    local what, id, n = words[1], words[2], words[3]
    local function script(name) return me:script(name) or error(`"! {does}" needs the script {name} on {me.name}`, 0) end
    if what == "set" then values[id] = literal(does:match("^%S+%s+%S+%s+(.+)$") or "true")
    elseif what == "add" then values[id] = (tonumber(values[id]) or 0) + (tonumber(n) or 1)
    elseif what == "give" then script("inventory").add(id, tonumber(n) or 1)
    elseif what == "take" then script("inventory").remove(id, tonumber(n) or 1)
    elseif what == "start" then script("quests").start(id)
    elseif what == "advance" then script("quests").advance(id)
    elseif what == "fail" then script("quests").fail(id)
    elseif what == "do" then events.emit("dialogue_do:" .. (id or ""), me)
    else error(`"! {does}": it's set, add, give, take, start, advance, fail or do`, 0) end
end

local function words_of(words, key)
    if key and text.has(key) then words = text.get(key) end
    return (words:gsub("{([^}]+)}", function(name)
        local v = value_of(trim(name))
        return if v == nil then "" else tostring(v)
    end))
end

local function finish()
    local name = talk.name
    talk = nil
    events.emit("dialogue", me)
    if name then events.emit("talked:" .. name, me) end
end

-- The choices from here on that can be given now, and where they end.
local function offered(at)
    local list, part = {}, talk.parts[talk.part]
    while part[at] and part[at].choice do
        local c = part[at]
        if not c.needs or is_so(c.needs) then table.insert(list, { text = words_of(c.choice, c.key), to = c.to }) end
        at += 1
    end
    return list, at
end

-- Goes on to the next line or the choices.
local function follow()
    local steps = 0
    while true do
        steps += 1
        if steps > 1000 then error(talk.file .. ": it goes round without saying anything", 0) end
        local step = talk.parts[talk.part][talk.at]
        if not step then return finish() end
        local where = nil
        if step.choice then
            local list
            list, talk.at = offered(talk.at)
            if #list > 0 then
                talk.choices = list
                return events.emit("dialogue", me)
            end
            continue
        elseif step.says then
            talk.at += 1
            local who = step.who
            talk.line = { who = if text.has("name." .. who) then text.get("name." .. who) else who, text = words_of(step.says, step.key) }
            talk.choices = nil
            if #offered(talk.at) > 0 then return follow() end -- they're shown with the line before them
            return events.emit("dialogue", me)
        elseif step.does then act(step.does)
        elseif not step.asks or is_so(step.asks) then where = step.to end
        if not talk then return end -- what it did ended it
        if where == "end" then return finish() end
        if where then talk.part, talk.at = where, 1 else talk.at += 1 end
    end
end

function on_enable(self) me = self end

-- Begins a conversation: with an object, or a name. False when one is going on.
function start(file, with, part)
    if talk then return false end
    local name = if type(with) == "string" then with elseif with then with.name else nil
    talk = { file = file, parts = read(file), with = with, name = name, part = part or "start", at = 1 }
    if not talk.parts[talk.part] then
        talk = nil
        error(`{file} has no part named {part}`, 2)
    end
    follow()
    return true
end

function talking() return talk ~= nil end
function with() return talk and talk.with end

-- What's said now: { who, text }.
function line() return talk and talk.line end

-- What can be answered: a list of texts, or an empty one.
function choices()
    local out = {}
    for i, c in talk and talk.choices or {} do out[i] = c.text end
    return out
end

-- After a line without choices.
function go_on()
    if not talk or talk.choices then return false end
    follow()
    return true
end

function choose(n)
    local c = talk and talk.choices and talk.choices[n]
    if not c then return false end
    talk.choices, talk.line = nil, nil
    if c.to == "end" then finish() return true end
    if c.to then talk.part, talk.at = c.to, 1 end
    follow()
    return true
end

-- Ends it here and now, as when the player walks away.
function stop()
    if talk then finish() end
end

function get(name) return values[name] end
function set(name, value) values[name] = value end

-- For a save file: json.encode(dialogue.saved()), and dialogue.restore(json.decode(text)). It's the values that conversations have set.
function saved() return table.clone(values) end
function restore(from) values = table.clone(from) end
