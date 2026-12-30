-- Parcels come along the belt. Push each into the bin of its color and shape: 1, 2 and 3, or a click on a pusher.
-- Mods add kinds of parcel: scene.find("Game"):script("game").add_kind({ prefab = "...", bin = 1, points = 2 }). Without a bin, any will do.
properties = { parcels = 24, first_wait = 2.6, last_wait = 1.5 }

local BINS = { -2, 1, 4 }
local kinds, there, pushers, ready = {}, {}, {}, {}
local score, sorted, sent, wait, playing, dice = 0, 0, 0, 0, false, 7

function add_kind(kind)
    table.insert(kinds, kind)
end

function result() -- for mods and tests
    return { score = score, sorted = sorted, sent = sent, kinds = #kinds, playing = playing }
end

local function roll(most) -- the same parcels in every game
    dice = (dice * 1103515245 + 12345) % 2147483648
    return dice // 65536 % most + 1
end

local function show()
    ui.set_text("Score", score .. (if score == 1 then " point" else " points"))
    ui.set_text("Left", (properties.parcels - sent) .. " to come")
end

local function begin()
    for _, p in there do p.it:destroy() end
    there, score, sorted, sent, wait, playing, dice = {}, 0, 0, 0, 0.5, true, 7
    ui.hide("End")
    show()
end

local function push(i)
    if not playing or ready[i] > 0 then return end
    ready[i] = 0.45
    local x, plate = BINS[i], pushers[i]
    tween.stop_all(plate)
    plate.position = vec(x, 0.72, 0.85)
    tween.to(plate, "position.z", -0.25, 0.12, { ease = "out", on_done = function() tween.to(plate, "position.z", 0.85, 0.28, { ease = "in_out" }) end })
    audio.play("Sounds/push.wav", 0.5)
    for _, p in there do
        local at = p.it.position
        if not p.pushed and math.abs(at.x - x) < 0.75 and math.abs(at.z) < 0.6 then
            p.pushed = true
            p.it.velocity = vec((x - at.x) * 1.6, 2.4, -3.6)
        end
    end
end

function on_start(self)
    for i = 1, #BINS do pushers[i], ready[i] = scene.find("Pusher " .. i), 0 end
    for _, kind in json.decode(assets.read_text("Data/parcels.json")) do add_kind(kind) end
    begin()
end

function again(self) begin() end

local function counted(p, i)
    p.counted = true
    local good = i and (not p.kind.bin or p.kind.bin == i)
    if good then
        score += p.kind.points or 1
        sorted += 1
        local lamp = scene.find("Bin Lamp " .. i)
        lamp.Light.intensity = 14
        tween.to(lamp, "Light.intensity", 1.5, 0.7)
    end
    audio.play(if good then "Sounds/good.wav" else "Sounds/bad.wav", 0.5)
    ui.set_text("Say", if good then "" elseif i then "The wrong bin" else "Missed one")
    p.it:destroy(1.2)
    show()
end

function on_update(self, dt)
    for i = 1, #BINS do
        ready[i] -= dt
        if input.pressed(tostring(i)) then push(i) end
    end
    if input.mouse_pressed("left") and not scene.find("Mods").active then
        local ray = camera.screen_ray(input.mouse_position())
        local hit = physics.raycast_3d(ray.origin, ray.origin + ray.direction * 60, nil, nil, true)
        for i, plate in pushers do
            if hit and hit.entity == plate then push(i) end
        end
    end
    if not playing then return end
    wait -= dt
    if wait <= 0 and sent < properties.parcels then
        wait = properties.first_wait + (properties.last_wait - properties.first_wait) * sent / properties.parcels
        sent += 1
        local kind = kinds[roll(#kinds)]
        table.insert(there, { it = scene.instantiate(kind.prefab, vec(-6.4, 1.9, 0)), kind = kind })
        show()
    end
    local waiting = {}
    for _, p in there do
        local at = p.it.position
        if at.z < -1.25 and p.pushed then
            local best = nil
            for i, x in BINS do
                if math.abs(at.x - x) < 1.1 then best = i end
            end
            counted(p, best)
        elseif at.x > 7.2 or at.y < -1 then
            counted(p, nil)
        end
        if not p.counted then table.insert(waiting, p) end
    end
    there = waiting
    if sent == properties.parcels and #there == 0 then
        playing = false
        ui.show("End")
        ui.set_text("End Text", sorted .. " of " .. sent .. " parcels in the right bin, " .. score .. " points")
    end
end
