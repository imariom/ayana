-- In the Inspector, under an inventory: what its file says there is, what's wrong with it, and what this one begins with.
local BAG = "Packages/ayana.items/Scripts/inventory.lua"
local chosen, count, new_name = 1, 1, ""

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

editor.inspector { title = "Its Items", icon = "box", script = BAG, draw = function(ui, object)
    local path = editor.property(object, BAG, "file")
    local said, wrong = read(path)
    if wrong then return ui.note(wrong) end
    if not said then
        ui.note("There's no " .. path .. " yet.")
        if ui.button("Create it", { icon = "file-code" }) then
            editor.write(path, json.encode({ coin = { name = "Coin", stack = 999 }, bread = { name = "Bread", stack = 10, price = 4, use = { health = 20 } } }, true) .. "\n")
        end
        return
    end
    local ids = names_of(said)
    local starts = editor.property(object, BAG, "starts_with")
    for id in starts:gmatch("([%w_%.]+)%s*%d*") do
        if not said[id] then ui.note("It begins with " .. id .. ", which isn't in the file.") end
    end
    if #ids > 0 then
        chosen = math.min(ui.list(ids, chosen), #ids)
        local item, changed, new = said[ids[chosen]], false, nil
        local name, stack, price
        name, new = ui.field("Name", item.name or "", { tip = "What players read, or a key of the .strings files" })
        if new then item.name, changed = name, true end
        stack, new = ui.number("Stack", item.stack or 1, { min = 1, max = 9999, step = 1, tip = "How many go in one place" })
        if new then item.stack, changed = stack, true end
        price, new = ui.number("Price", item.price or 0, { min = 0, max = 99999, step = 1 })
        if new then item.price, changed = price, true end
        if changed then editor.write(path, json.encode(said, true) .. "\n") end
        count = ui.number("How many", count, { min = 1, max = 999, step = 1 })
        if ui.button("Add to what it begins with") then
            editor.set_property(object, BAG, "starts_with", (if starts == "" then "" else starts .. ", ") .. ids[chosen] .. " " .. count)
        end
    end
    new_name = ui.field("New item", new_name, { tip = "What scripts and quests call it: letters, digits and _" })
    if ui.button("Add it to the file", { disabled = not new_name:match("^[%a_][%w_]*$") or said[new_name] ~= nil }) then
        said[new_name] = { name = new_name, stack = 1 }
        editor.write(path, json.encode(said, true) .. "\n")
        new_name = ""
    end
end }
