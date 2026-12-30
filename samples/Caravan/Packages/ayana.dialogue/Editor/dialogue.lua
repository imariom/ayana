-- The Dialogue panel: the project's conversations, what's wrong with them, and their keys for translators.
local chosen, language = 1, "en"

local function trim(s) return (s:match("^%s*(.-)%s*$")) end

local function talks()
    local out = {}
    for _, path in editor.assets() do
        if path:sub(-4) == ".txt" and assets.read_text(path):find("==%s*start%s*\r?\n") then table.insert(out, path) end
    end
    table.sort(out)
    return out
end

-- Each line of a file: its text without a key, its key, and the part it's in, when it's something that players read.
local function lines(text)
    local out, part, number = {}, nil, 0
    for raw in (text:gsub("\n?$", "\n", 1)):gmatch("(.-)\r?\n") do
        number += 1
        local s = trim(raw)
        local first = s:sub(1, 1)
        local name = s:match("^==%s*([%w_]+)$")
        local line = { raw = raw, number = number, to = if first == "#" then nil else s:match("%->%s*([%w_]+)$") }
        if name then
            part = name
            line.starts = name
        elseif s ~= "" and first ~= "#" and first ~= "?" and first ~= "!" and s:sub(1, 2) ~= "->" then
            local before, after = raw:match("^(.-)(%s*%->%s*[%w_]+%s*)$")
            before, after = before or raw:gsub("%s+$", ""), after or ""
            local words, key = before:match("^(.-)%s*@([%w_%.%-]+)$")
            line.part, line.before, line.after, line.key = part, words or before, after, key
            line.words = trim((words or before):gsub("^%s*%*%s*", ""):gsub("^%[.-%]%s*", ""))
            if first ~= "*" then line.words = line.words:match("^[^:]+:%s+(.+)$") end
        end
        table.insert(out, line)
    end
    return out
end

local function problems(list)
    local parts, out = { ["end"] = true }, {}
    for _, l in list do
        if l.starts then parts[l.starts] = true end
    end
    for _, l in list do
        if l.to and not parts[l.to] then table.insert(out, `Line {l.number}: there's no part named {l.to}`) end
        if l.before and not l.words then table.insert(out, `Line {l.number}: a line is "Name: what they say"`) end
        if l.before and not l.part then table.insert(out, `Line {l.number}: a part begins with == and its name`) end
    end
    return out
end

-- Gives each line a key, and puts what's new in the language's .strings.
local function give_keys(path, list)
    local stem = path:match("([^/]+)%.txt$"):lower():gsub("[^%w_]", "_")
    local taken, counts, out, new = {}, {}, {}, {}
    for _, l in list do
        if l.key then taken[l.key] = true end
    end
    local strings = "Localization/" .. language .. ".strings"
    local before = if assets.exists(strings) then assets.read_text(strings) else ""
    local there = {}
    for key in before:gmatch("[^\r\n]+") do there[trim(key:match("^(.-)=") or "")] = true end
    for _, l in list do
        if l.words and l.part then
            while not l.key do
                counts[l.part] = (counts[l.part] or 0) + 1
                local key = `{stem}.{l.part}.{counts[l.part]}`
                if not taken[key] then l.key = key end
            end
            if not there[l.key] then table.insert(new, `{l.key} = {l.words}`) end
            table.insert(out, `{l.before} @{l.key}{l.after}`)
        else
            table.insert(out, l.raw)
        end
    end
    editor.step("Give Keys to " .. path:match("[^/]+$"), function()
        editor.write(path, table.concat(out, "\n") .. "\n")
        if #new > 0 then
            if before ~= "" and before:sub(-1) ~= "\n" then before ..= "\n" end
            editor.write(strings, before .. table.concat(new, "\n") .. "\n")
        end
    end)
end

local FIRST = [[
== start
Mira: Hello, traveller.
* Hello. Who are you? -> who
* Goodbye.

== who
Mira: Mira. I keep the well.
]]

editor.panel { title = "Dialogue", icon = "type", draw = function(ui)
    local all = talks()
    if #all == 0 then
        ui.note("A conversation is a text file with a part named start.")
    else
        chosen = math.min(ui.list(all, chosen), #all)
        local list = lines(assets.read_text(all[chosen]))
        local spoken, keyed = 0, 0
        for _, l in list do
            if l.words then
                spoken += 1
                if l.key then keyed += 1 end
            end
        end
        ui.text(`{spoken} lines, {keyed} with a key for translators`)
        for _, p in problems(list) do ui.note(p) end
        language = ui.field("Written in", language, { tip = "The language's code: its words go to Localization/<code>.strings" })
        if ui.button("Give keys", { disabled = keyed == spoken or #problems(list) > 0 or not language:match("^[%w_%-]+$"), tip = "So that it can be translated" }) then
            give_keys(all[chosen], list)
        end
        ui.separator()
    end
    if ui.button("New conversation", { icon = "file-code" }) then
        local n = 1
        while assets.exists(`Talks/talk{n}.txt`) do n += 1 end
        editor.write(`Talks/talk{n}.txt`, FIRST)
    end
end }
