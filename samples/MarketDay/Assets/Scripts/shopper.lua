-- The shopper: WASD or the arrows. It walks on the Navigation Mesh as the crowd does, so that they walk around each other.
properties = { speed = 2.8 }

local LIST = { "Green apples", "Bread", "Flowers", "Fish", "Cheese" }
local PICTURES = { ["Green apples"] = "🍏", Bread = "🍞", Flowers = "💐", Fish = "🐟", Cheese = "🧀" } -- from the emoji font in Fonts (D-442)
local map, stalls, bought, near, language = nil, nil, {}, nil, ""

-- A stall's text in the player's language: "stall.red_apples" is its name, "call.red_apples" what its keeper calls.
local function key(kind, thing) return kind .. "." .. string.gsub(string.lower(thing), " ", "_") end

local function say(what: string?, thing: string?) ui.set_text("Say", what and string.format(text.get("say." .. what), thing and text.get(key("stall", thing))) or "") end

local function show_list()
    local lines = {}
    for _, thing in LIST do table.insert(lines, (bought[thing] and "✓  " or "○  ") .. PICTURES[thing] .. "  " .. text.get(key("stall", thing))) end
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
    captions.show("sound.coins")
    if game.state.bought == #LIST then
        say("done")
        ui.show("Stamp")
        print("The list is done")
    else
        say("bought", thing)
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
        say(nil)
        return
    end
    captions.show(key("call", near.name), 0, key("stall", near.name))
    if not table.find(LIST, near.name) then say("not_listed", near.name)
    elseif bought[near.name] then say("already", near.name)
    else say("buy", near.name) end
end

function on_update(self, dt)
    if language ~= text.language() then -- picked in the settings
        language, near = text.language(), nil
        show_list()
    end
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
