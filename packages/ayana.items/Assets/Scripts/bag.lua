-- Shows an inventory on the screen. It's on Prefabs/Bag.prefab, which is yours to change: it fills what's there under it, by name.
--   "Slot 1", "Slot 2" ...: an image each, with an "Icon" and a "Count"        "Name", "About": the chosen one's words        "Use": a button
-- Other scripts: scene.find("Bag"):script("bag").show(player), and hide().
properties = { picked = vec(1, 0.8, 0.42), plain = vec(0.16, 0.19, 0.28) }

local me, panel, whose, chosen = nil, nil, nil, 0
local slots = {}
local parts = {} -- everything under this, by name

local function gather(e)
    for _, c in e:children() do
        parts[c.name] = c
        gather(c)
    end
end

-- A name that's a key of the project's .strings is written in the player's language.
local function said(t) return if t and text.has(t) then text.get(t) else t or "" end

local function own(key, words) return if text.has(key) then text.get(key) else words end

local function rgb(c) return { x = c.x, y = c.y, z = c.z, w = 1 } end

local function inventory() return whose and whose.exists and whose:script("inventory") end

local function write(name, words)
    local e = parts[name]
    if e then e.UiText.text = words end
end

local function fill()
    local bag = inventory()
    if not bag then return end
    for i, slot in slots do
        local id, count = bag.at(i)
        local item = id and bag.about(id)
        local icon, number = parts[slot.name .. " Icon"], parts[slot.name .. " Count"]
        icon.active = item ~= nil
        if item then
            if item.icon then icon.UiImage.texture = item.icon end
            local c = item.color or { 1, 1, 1 }
            icon.UiImage.color = { x = c[1], y = c[2], z = c[3], w = 1 }
        end
        number.UiText.text = if count and count > 1 then tostring(count) else ""
        slot.UiImage.color = rgb(if i == chosen and item then properties.picked else properties.plain)
    end
    local id = bag.at(chosen)
    local item = id and bag.about(id)
    write("Name", said(item and item.name or id))
    write("About", said(item and item.about))
    local use = parts.Use
    if use then
        use.active = item ~= nil and (item.use ~= nil or item.wear ~= nil)
        if use.active then write("Use Label", if item.wear then own("bag.wear", "Wear") else own("bag.use", "Use")) end
    end
end

function on_enable(self)
    if me then return end
    me = self
    gather(self)
    panel = parts.Panel
    panel.active = false
    while parts["Slot " .. #slots + 1] do table.insert(slots, parts["Slot " .. #slots + 1]) end
    events.on("inventory", function(who) if who == whose then fill() end end)
end

function show(who)
    whose, chosen = who, 0
    panel.active = true
    fill()
end

function hide() panel.active = false end
function shown() return panel ~= nil and panel.active end

-- The slots' On Click.
function choose(self, slot)
    chosen = tonumber(slot.name:match("%d+$")) or 0
    fill()
end

-- The button's On Click.
function use_it(self)
    local bag = inventory()
    if bag then bag.use(chosen) end
end
