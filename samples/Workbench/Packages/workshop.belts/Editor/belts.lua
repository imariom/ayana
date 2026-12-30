-- What the package adds to the editor (docs/EXTENSIONS.md): a panel, a tool, an Inspector section and a menu item.
local SCRIPT, PREFAB = "Packages/workshop.belts/Scripts/belt.lua", "Packages/workshop.belts/Prefabs/Belt.prefab"
local count, speed = 3, 1.6

local function belts()
    local out = {}
    for _, e in scene.find_all("Belt") do table.insert(out, e) end
    return out
end

local function reverse(list)
    for _, e in list do editor.set_property(e, SCRIPT, "forwards", not editor.property(e, SCRIPT, "forwards")) end
end

-- One after another, from the end of `last` or from `at`.
local function row(at, turn, many)
    local made = {}
    local a = math.rad(turn)
    for i = 1, many do
        local e = editor.create(PREFAB, at + vec(math.cos(a), 0, -math.sin(a)) * (i - 1) * 2)
        e.rotation_3d = vec(0, turn, 0)
        table.insert(made, e)
    end
    editor.select(made)
    return made
end

editor.panel { title = "Belts", icon = "rows", draw = function(ui)
    local all = belts()
    ui.heading(#all .. (if #all == 1 then " belt in this scene" else " belts in this scene"))
    local changed
    speed, changed = ui.number("Speed", speed, { min = 0, max = 6, step = 0.1, tip = "Of all of them, in units a second" })
    if changed then
        editor.step("Set the Belts' Speed", function()
            for _, e in all do editor.set_property(e, SCRIPT, "speed", speed) end
        end)
    end
    ui.row(2)
    if ui.button("Reverse all", { disabled = #all == 0 }) then
        editor.step("Reverse the Belts", function() reverse(all) end)
    end
    if ui.button("Select all", { disabled = #all == 0 }) then editor.select(all) end
    ui.separator()
    count = ui.number("How many", count, { min = 1, max = 12, step = 1 })
    if ui.button("Add a row", { icon = "rows", tip = "At the middle of the scene, along X" }) then
        editor.step("Add a Row of Belts", function() row(vec(0, 0, 0), 0, count) end)
    end
    ui.note("Or choose the Belt tool in the Scene view and click where each goes.")
end }

editor.inspector { title = "Belt", icon = "rows", script = SCRIPT, draw = function(ui, e)
    ui.row(2)
    if ui.button("Reverse") then editor.step("Reverse the Belt", function() reverse({ e }) end) end
    if ui.button("Add one after it") then
        editor.step("Add a Belt", function() row(e.position + e.right * 2, e.rotation_3d.y, 1) end)
    end
end }

editor.tool { name = "Belt", icon = "rows", help = "Click: a belt. With Alt: across",
    press = function(hit)
        if not hit then return end
        local p = hit.point
        row(vec(math.round(p.x), p.y, math.round(p.z)), if hit.alt then 90 else 0, 1)
    end,
    draw = function(view, hit)
        if not hit then return end
        local p = vec(math.round(hit.point.x), hit.point.y, math.round(hit.point.z))
        local along = if hit.alt then vec(0, 0, -1) else vec(1, 0, 0)
        view.line(p - along, p + along, "accent")
        view.circle(p + along, 0.15, "accent")
    end }

editor.menu { path = "Tools/Belts/Reverse Selected", run = function()
    local chosen = {}
    for _, e in editor.selection() do
        if e.tag == "Belt" then table.insert(chosen, e) end
    end
    reverse(chosen)
end, enabled = function() return #editor.selection() > 0 end }
