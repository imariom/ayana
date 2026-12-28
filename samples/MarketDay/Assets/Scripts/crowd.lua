-- Makes the crowd, and sends each of them from stall to stall (Market Day, D-386). Everyone is an object of their own.
properties = { count = 240, half = 17 }

local all, map, turn, stalls, kinds, ready = {}, nil, 0, nil, {}, 0

-- Somewhere in the square, but not in the fountain or a stall.
local function anywhere()
    for try = 1, 20 do
        local to = vec((math.random() * 2 - 1) * properties.half, 0, (math.random() * 2 - 1) * properties.half)
        local free = vector.magnitude(to) > 3.6
        for _, stall in stalls do free = free and vector.magnitude(stall.position - to) > 2.6 end
        if free then return to end
    end
    return vec(0, 0, 6)
end

-- A place at the counter of a stall, or somewhere in the square.
local function somewhere()
    if math.random() < 0.25 then return anywhere(), nil end
    local stall = stalls[math.random(#stalls)]
    local out = stall.position.x > 0 and -1 or 1
    return stall.position + vec(out * (1.5 + math.random() * 1.1), 0, (math.random() * 2 - 1) * 1.7), stall
end

local function send(one)
    local to, stall = somewhere()
    if one.who:walk_to(map, to, one.speed) then
        one.stall, one.goes = stall, true
        one.who:play_clip("Walk")
        one.who.Animator3D.speed = one.speed / 1.2 -- the steps of the clip are made for 1.2
    end
end

function on_start(self)
    map, stalls = scene.find("Navigation"), scene.find_all("Stall")
    game.state.visits = 0
    kinds = scene.find_all("Kind")
    screen.fade(1, 0)
end

-- A few more people. All of them at once would take too long for one frame on a slow computer.
local function add_some(most)
    if ready < #kinds then -- first their models, as the first clip of each is read from its file
        ready += 1
        kinds[ready]:play_clip("Walk")
        return
    end
    for _ = 1, math.min(most, properties.count - #all) do
        local who = scene.spawn(kinds[#all % #kinds + 1], anywhere())
        if not who then break end
        table.insert(all, { who = who, speed = 0.95 + math.random() * 0.6, wait = 0 })
        send(all[#all])
    end
    if #all < properties.count then return end
    for _, kind in kinds do kind:destroy() end
    kinds = {}
    game.state.people = #all
    screen.fade(0, 0.8)
end

function on_update(self, dt)
    if #kinds > 0 then return add_some(12) end
    local now = game.time()
    for i = 1, math.min(20, #all) do -- the next 20 of them: each is asked about five times a second
        turn = turn % #all + 1
        local one = all[turn]
        if one.goes and not one.who:walking() then
            one.goes, one.wait = false, now + (one.stall and 3 + math.random() * 6 or 0.5)
            one.who:play_clip("Idle")
            one.who.Animator3D.speed = 1
            if one.stall then
                local at, stall = one.who.position, one.stall.position
                one.who:look_at(at - vec(stall.x - at.x, 0, 0)) -- to the counter; the model looks along +Z
                game.state.visits += 1
            end
        elseif not one.goes and now > one.wait then
            send(one)
        end
    end
end
