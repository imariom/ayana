-- Garden.lua: the round. Who plays, where the berries are, who brought home how many, both cameras and the words
-- on the screen. The same as Garden.cs and Garden.cpp.
local ROUND, FULL, GROWS, GOLDEN = 60, 5, 8, 12 -- seconds of a round, berries one can carry, seconds until a berry is back
local NAMES = { "One", "Two" }
local COLORS = { "Coral", "Teal" }

local pips, baskets, cameras = {}, {}, {}
local bushes = {} -- { berry, back }: when it's ripe again
local loose = {} -- { berry, speed, ready, gone }: thrown out of someone's hands
local golden, golden_at = nil, 0
local home = { 0, 0 }
local left, shown, rest = 0, 0, 0

local function players(): number return if game.state.two then 2 else 1 end

local function flat(a, b): number -- how far apart, seen from above
    return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2)
end

local function show_scores()
    ui.set_text("Solo Score", tostring(home[1]))
    ui.set_text("Score One", tostring(home[1]))
    ui.set_text("Score Two", tostring(home[2]))
    local round = not ui.find("Lobby").active
    ui.show("Time", round)
    ui.show("Solo Score", round and not game.state.two)
    ui.show("Score One", round and game.state.two)
    ui.show("Score Two", round and game.state.two)
end

-- The second player is there from now on: each has half of the screen, and plays with devices of their own.
local function join(first: string, second: string)
    input.set_devices(1, first)
    input.set_devices(2, second)
    game.state.two = true
    pips[2].active = true
    cameras[2].active = true
    cameras[1].CameraComponent.screenSize = vec(0.5, 1)
    ui.show("Divider")
    ui.set_text("Join", "Coral: WASD, Space, Left Shift.  Teal: arrows, Enter, Right Shift")
    if second ~= "keyboard_right" then ui.set_text("Join", "Coral: WASD, Space, Shift.  Teal: stick, A, X") end
    show_scores()
    audio.play("Sounds/home.wav", 0.6)
    print(`game: a second player joins with {second} at frame {game.frame()}`)
end

local function someone_joins(): boolean
    if game.state.two then return false end
    local device = input.last_device()
    if input.pressed("enter") then
        join("keyboard_left", "keyboard_right")
    elseif device:sub(1, 3) == "pad" and input.pad_pressed("start") then
        join("keyboard", device)
    else
        return false
    end
    return true
end

local function begin()
    game.state.playing = true
    game.state.carried = { 0, 0 }
    home = { 0, 0 }
    left, shown, golden_at = ROUND, 0, GOLDEN
    golden.active = false
    for _, b in bushes do
        b.berry.active = true
        b.back = 0
    end
    for _, l in loose do l.berry.active = false end
    for _, name in NAMES do
        for i = 1, 12 do scene.find(`Basket {name} {i}`).active = false end
    end
    ui.show("Lobby", false)
    show_scores()
    events.emit("begin")
    print(`game: a round for {players()} begins at frame {game.frame()}`)
end

local function finish()
    game.state.playing = false
    game.state.winner = if not game.state.two or home[1] > home[2] then 1 elseif home[2] > home[1] then 2 else 0
    rest = 1.5
    local title = `{home[1]} berries brought home`
    if game.state.two then
        title = if game.state.winner == 0 then `{home[1]} each: a draw` else `{COLORS[game.state.winner]} wins, {math.max(home[1], home[2])} to {math.min(home[1], home[2])}`
    end
    ui.set_text("Title", title)
    ui.set_text("Begin", "Jump to play again")
    ui.show("Lobby")
    show_scores()
    audio.play("Sounds/end.wav", 0.7)
    print(`game: {title} at frame {game.frame()}`)
end

-- What someone carried flies apart in a ring. Into the sea, it's gone.
local function scatter(who: number)
    local count = game.state.carried[who]
    game.state.carried[who] = 0
    for _, l in loose do
        if count == 0 then break end
        if not l.berry.active then
            local a = count * 2.4 + who
            l.berry.position = pips[who].position + vec(0, 1.3, 0)
            l.berry.active = true
            l.speed = vec(math.sin(a) * 3.2, 5, math.cos(a) * 3.2)
            l.ready, l.gone = game.time() + 0.6, game.time() + 7
            count -= 1
        end
    end
end

local function take(who: number, count: number)
    game.state.carried[who] = math.min(FULL, game.state.carried[who] + count)
    audio.play("Sounds/pick.wav", 0.5, 0.9 + 0.1 * game.state.carried[who])
end

local function pick(who: number)
    local at, now = pips[who].position, game.time()
    for _, b in bushes do
        if b.berry.active and game.state.carried[who] < FULL and flat(at, b.berry.position) < 1.05 then
            b.berry.active = false
            b.back = now + GROWS
            take(who, 1)
        end
    end
    for _, l in loose do
        if l.berry.active and now > l.ready and game.state.carried[who] < FULL and vector.magnitude(at + vec(0, 0.3, 0) - l.berry.position) < 0.9 then
            l.berry.active = false
            take(who, 1)
        end
    end
    if golden.active and flat(at, golden.position) < 0.9 then -- as many as one can carry, at once
        golden.active = false
        take(who, FULL)
        print(`game: {COLORS[who]} has the golden berry at frame {game.frame()}`)
    end
end

local function bring_home(who: number)
    local count = game.state.carried[who]
    if count == 0 or flat(pips[who].position, baskets[who].position) > 1.6 then return end
    for i = home[who] + 1, math.min(12, home[who] + count) do scene.find(`Basket {NAMES[who]} {i}`).active = true end
    home[who] += count
    game.state.carried[who] = 0
    show_scores()
    audio.play("Sounds/home.wav", 0.7)
    events.emit("home", who)
    print(`game: {COLORS[who]} brings {count} home at frame {game.frame()}: {home[who]}`)
end

function on_start(self)
    game.state.playing, game.state.two, game.state.winner = false, false, 0
    game.state.carried, game.state.bumping = { 0, 0 }, { false, false }
    for i, name in NAMES do
        pips[i], baskets[i], cameras[i] = scene.find(`Pip {name}`), scene.find(`Basket {name}`), scene.find(`Camera {name}`)
    end
    for i = 1, 9 do bushes[i] = { berry = scene.find(`Berry {i}`), back = 0 } end
    for i = 1, 10 do loose[i] = { berry = scene.find(`Loose Berry {i}`), speed = vec(0, 0, 0), ready = 0, gone = 0 } end
    golden = scene.find("Golden Berry")
end

function on_update(self, dt)
    local joined = someone_joins()
    if not game.state.playing then
        rest -= dt
        if rest <= 0 and not joined and input.action_pressed("jump") then begin() end
        return
    end

    left -= dt
    if math.ceil(left) ~= shown then
        shown = math.ceil(left)
        ui.set_text("Time Text", tostring(shown))
    end
    if left <= 0 then return finish() end

    local now = game.time()
    for _, b in bushes do
        if not b.berry.active and now > b.back then
            b.berry.active = true
            b.berry.scale = vec(0.05, 0.05, 0.05)
            tween.to(b.berry, "Transform.scale", vec(0.42, 0.395, 0.42), 0.5, { ease = "back" })
        end
    end
    if not golden.active and ROUND - left > golden_at then
        golden.active = true
        golden_at += GOLDEN
    end
    golden.position = vec(0, 2 + 0.15 * math.sin(now * 3), 0)
    for _, l in loose do
        if l.berry.active then
            local from = l.berry.position
            local to = from + l.speed * dt
            l.speed += vec(0, -18 * dt, 0)
            local hit = physics.raycast(from, to - vec(0, 0.18, 0), pips[1])
            if hit then
                to = hit.point + vec(0, 0.18, 0)
                l.speed = vec(l.speed.x * 0.4, math.max(0, -l.speed.y * 0.4 - 0.8), l.speed.z * 0.4)
            end
            l.berry.position = to
            if now > l.gone or to.y < -1.2 then l.berry.active = false end
        end
    end

    for who = 1, players() do
        pick(who)
        bring_home(who)
        if pips[who].position.y < -1.3 then
            game.state.carried[who] = 0
            audio.play("Sounds/splash.wav", 0.6)
            events.emit("fell", who)
            print(`game: {COLORS[who]} falls in the sea at frame {game.frame()}`)
        end
        local other = 3 - who
        if game.state.two and game.state.bumping[who] and vector.magnitude(pips[1].position - pips[2].position) < 1.15 then
            game.state.bumping[who] = false
            print(`game: {COLORS[who]} bumps {COLORS[other]}, who had {game.state.carried[other]}, at frame {game.frame()}`)
            scatter(other)
            audio.play("Sounds/bump.wav", 0.8)
            events.emit("bumped", other)
        end
    end
end

function on_late_update(self, dt)
    for who = 1, players() do
        local away = if game.state.two then vec(0, 7.8, 8.8) else vec(0, 7.2, 8.5)
        local from, to = cameras[who].position, pips[who].position + away
        cameras[who].position = from + (to - from) * math.min(1, dt * 5)
    end
end
