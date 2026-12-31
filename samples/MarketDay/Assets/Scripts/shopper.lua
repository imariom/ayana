-- The shopper: WASD or the arrows. It walks on the Navigation Mesh as the crowd does, so that they walk around each other.
properties = { speed = 2.8 }

local LIST = { "Green apples", "Bread", "Flowers", "Fish", "Cheese" }
local CALLS = { -- what the keepers call to whoever comes near
    ["Green apples"] = "Green apples, crisp and sour!",
    ["Bread"] = "Bread, still warm!",
    ["Flowers"] = "Flowers for your table!",
    ["Fish"] = "Fish, caught this morning!",
    ["Cheese"] = "Cheese from the hills!",
    ["Red apples"] = "Red apples, sweet as honey!",
    ["Pumpkins"] = "Pumpkins, big ones!",
    ["Pots"] = "Pots that don't leak!",
    ["Lemons"] = "Lemons, full of sun!",
    ["Cloth"] = "Cloth in every color!",
}
local map, stalls, bought, near = nil, nil, {}, nil

local function show_list()
    local lines = {}
    for _, thing in LIST do table.insert(lines, (bought[thing] and "[x]  " or "[  ]  ") .. thing) end
    ui.set_text("List", table.concat(lines, "\n"))
end

function on_start(self)
    map, stalls = scene.find("Navigation"), scene.find_all("Stall")
    game.state.bought = 0
    ui.show("Stamp", false)
    show_list()
end

local function buy(self, thing)
    bought[thing] = true
    game.state.bought += 1
    show_list()
    self:play_sound()
    captions.show("[coins clink]")
    if game.state.bought == #LIST then
        ui.set_text("Say", "That's all of it. A good market day!")
        ui.show("Stamp")
        print("The list is done")
    else
        ui.set_text("Say", thing .. ": in the basket")
    end
end

local function look_around(self)
    local closest, far = nil, 3.5
    for _, stall in stalls do
        local d = vector.magnitude(stall.position - self.position)
        if d < far then closest, far = stall, d end
    end
    if closest == near then return end
    near = closest
    if not near then
        ui.set_text("Say", "")
        return
    end
    captions.show(CALLS[near.name], 0, near.name)
    if not table.find(LIST, near.name) then ui.set_text("Say", near.name .. ": not on the list")
    elseif bought[near.name] then ui.set_text("Say", near.name .. ": already in the basket")
    else ui.set_text("Say", near.name .. ": press E to buy") end
end

function on_update(self, dt)
    local x, y = input.axis("horizontal"), input.axis("vertical")
    local moving = math.abs(x) + math.abs(y) > 0.15 and not game.state.menu
    if moving then
        local way = vector.normalize(vec(x, 0, -y))
        for _, far in { 1.4, 0.7, 0.35 } do
            if self:walk_to(map, self.position + way * far, properties.speed) then break end
        end
    elseif self:walking() then
        self:walk_to(map, self.position, properties.speed)
    end
    local clip = moving and "Walk" or "Idle"
    if self.Animator3D.clip ~= clip then
        self:play_clip(clip)
        self.Animator3D.speed = moving and 2 or 1
    end
    look_around(self)
    if near and input.pressed("e") and not game.state.menu and table.find(LIST, near.name) and not bought[near.name] then buy(self, near.name) end
end
