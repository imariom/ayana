-- In the Inspector, under the script quests: the quests of its file, and what's wrong with them.
local QUESTS, BAG = "Packages/ayana.quests/Scripts/quests.lua", "Packages/ayana.items/Scripts/inventory.lua"
local chosen = 1

local function read(path)
    if not assets.exists(path) then return nil end
    local ok, said = pcall(function() return json.decode(assets.read_text(path)) end)
    if ok and type(said) == "table" then return said end
    return nil, "This file can't be read: it isn't JSON."
end

local function problems(all, items)
    local out = {}
    local function item(id, name)
        if items and not items[name] then table.insert(out, `{id}: there's no item {name}`) end
    end
    for id, q in all do
        for _, before in q.after or {} do
            if not all[before] then table.insert(out, `{id}: it's after {before}, which there isn't`) end
        end
        if q.next and not all[q.next] then table.insert(out, `{id}: next is {q.next}, which there isn't`) end
        for name in q.gives or {} do item(id, name) end
        if not q.steps or #q.steps == 0 then table.insert(out, id .. ": it has no steps") end
        for i, step in q.steps or {} do
            if step.have then item(id, step.have) end
            for name in step.take or {} do item(id, name) end
            if not step.have and not step.on then table.insert(out, `{id}, step {i}: only a script can end it, with advance("{id}")`) end
        end
    end
    table.sort(out)
    return out
end

editor.inspector { title = "Its Quests", icon = "scroll", script = QUESTS, draw = function(ui, object)
    local path = editor.property(object, QUESTS, "file")
    local said, wrong = read(path)
    if wrong then return ui.note(wrong) end
    if not said then
        ui.note("There's no " .. path .. " yet.")
        if ui.button("Create it", { icon = "file-code" }) then
            editor.write(path, json.encode({ welcome = { name = "Welcome", steps = { { text = "Talk to Mira", on = "talked:Mira" } } } }, true) .. "\n")
        end
        return
    end
    local ids = {}
    for id in said do table.insert(ids, id) end
    table.sort(ids)
    if #ids > 0 then
        chosen = math.min(ui.list(ids, chosen), #ids)
        local q = said[ids[chosen]]
        ui.heading(q.name or ids[chosen])
        for i, step in q.steps or {} do
            ui.text(`{i}. {step.text or "(no words)"}{if step.count then " x " .. step.count else ""}`)
        end
    end
    local ok, file = pcall(editor.property, object, BAG, "file")
    local list = problems(said, if ok then (read(file)) else nil)
    if #list > 0 then ui.separator() end
    for _, p in list do ui.note(p) end
end }
