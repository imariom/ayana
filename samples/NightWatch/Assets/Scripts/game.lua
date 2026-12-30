-- The rules: three maps, then out by the gate. A guard who catches you brings you back to it.
local taken, caught, time, pebbles, on, over = 0, 0, 0, 5, false, false
local me, gate, hint = nil, nil, ""
local START = vec(0, 0, 17.4)

function playing() return on end

local function menu(open)
    on = not open and not over
    input.set_cursor_locked(on)
end

local function say(text)
    hint = text
    timer.after(4, function() if hint == text then hint = "" end end)
end

function on_start(self)
    me, gate = scene.find("Explorer"), scene.find("Gate")
    ui.show("Menu", true)
    ui.show("Play", false)
    menu(true)
    events.on("caught", function()
        if not on then return end
        on = false
        caught += 1
        audio.play("Sounds/caught.wav", 0.7)
        screen.fade(1, 0.5)
        timer.after(1, function()
            me.position, me.velocity = START, vec(0, 0, 0)
            for _, guard in scene.find_all("Guard") do
                guard:script("guard").home(guard)
            end
            screen.fade(0, 0.6)
            on = true
            say("Back at the gate. The maps are still yours")
        end)
    end)
end

function start(self) -- the menu's button
    ui.show("Menu", false)
    ui.show("Play", true)
    menu(false)
    say("Three star maps are in there. Don't be seen")
end

function resume(self)
    ui.show("Pause", false)
    menu(false)
    game.resume()
end

function again(self)
    game.resume()
    game.restart()
end

-- A pebble lands where you look, and whoever hears it goes to see.
function throw()
    if pebbles == 0 then return say("No pebbles left") end
    pebbles -= 1
    local view = scene.find("Main Camera")
    local from = me.position + vec(0, 1.4, 0)
    local ahead = vector.normalize(vec(view.forward.x, 0, view.forward.z))
    local to = from + ahead * 11
    local hit = physics.cast_sphere(from, to, 0.1, me)
    if hit then to = from + (to - from) * math.max(hit.fraction - 0.03, 0) end
    local stone = scene.find("Pebble")
    stone.active = true
    stone.position = from
    local seconds = 0.15 + vector.magnitude(to - from) / 16
    tween.to(stone, "position", vec(to.x, 0.08, to.z), seconds, { ease = "in" })
    timer.after(seconds, function()
        senses.noise(vec(to.x, 0.2, to.z), 13)
        audio.play("Sounds/pebble.wav", 0.6)
    end)
end

local function flat(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2) end

function on_update(self, dt)
    if input.pressed("escape") and on then
        ui.show("Pause", true)
        menu(true)
        game.pause()
    end
    if not on then return end
    time += dt
    local near = nil
    for _, map in scene.find_all("Map") do
        if flat(map.position, me.position) < 1.7 then near = map end
    end
    if near and input.action_pressed("use") then
        near:destroy()
        taken += 1
        audio.play("Sounds/take.wav", 0.6)
        say(if taken == 3 then "That's all of them. Out, by the gate" else "A star map. " .. 3 - taken .. " to go")
    end
    local out = flat(me.position, vec(0, 0, 19)) < 1.8
    if taken == 3 and out and input.action_pressed("use") then
        over, on = true, false
        input.set_cursor_locked(false)
        audio.play("Sounds/won.wav", 0.7)
        ui.show("End", true)
        ui.set_text("End Text", string.format("%d:%02d, and caught %s", time // 60, time % 60,
            if caught == 0 then "never" elseif caught == 1 then "once" else caught .. " times"))
    end

    local sure, hunted = 0, false
    for _, guard in scene.find_all("Guard") do
        sure = math.max(sure, senses.sure(guard, me))
        hunted = hunted or senses.target(guard) ~= nil
    end
    ui.set_text("Maps", taken .. " of 3 maps")
    ui.set_text("Pebbles", pebbles .. " pebbles")
    ui.set_value("Seen", me:script("explorer").visible())
    ui.set_value("Sure", sure)
    ui.set_text("Alarm", if hunted then "They're after you" elseif sure > 0.05 then "Someone sees something" else "")
    ui.set_text("Hint", if near and near.exists then "E: take the map"
        elseif out and taken == 3 then "E: leave" elseif hint ~= "" then hint else "")
end

function result() return { taken = taken, caught = caught, pebbles = pebbles, playing = on, over = over } end
