-- The Mods page: which there are, and which are used from the next start (docs/MODS.md).
local ROWS = 4

local function show()
    local many = mods.count()
    for i = 1, ROWS do
        local id = mods.id(i)
        ui.show("Mod " .. i, id ~= "")
        if id ~= "" then
            ui.set_text("Mod Name " .. i, mods.name(id) .. "  " .. mods.version(id))
            local state = if mods.enabled(id) then "On" else "Off"
            if mods.enabled(id) ~= mods.used(id) then state ..= if mods.problem(id) ~= "" then ": can't be used" else ", from the next start" end
            ui.set_text("Mod State " .. i, state)
        end
    end
    ui.set_text("Mods Text", if many > 0 then "Choose one to switch it on or off." elseif mods.folder() ~= "" then "None yet. They go in the folder below." else "This run of the game takes no mods.")
    ui.set_text("Mods Folder", mods.folder())
end

function open_mods(self)
    ui.show("Mods")
    show()
end

function close_mods(self) ui.hide("Mods") end

function switch(self, sender)
    local id = mods.id(tonumber(string.match(sender.name, "%d+")))
    mods.set_enabled(id, not mods.enabled(id))
    show()
end
