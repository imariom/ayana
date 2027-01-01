-- Pip.lua: one of the two creatures. It runs, jumps and bumps, and its face and body show how it's doing, with the
-- morph targets of its model. The same as Pip.cs and Pip.cpp.
local SPEED, JUMP, DASH = 6.5, 8.6, 12

local who = 1
local look, start
local berries = {}
local facing, phase, alive = 0, 0, 0
local dash, dash_again, dizzy = 0, 0, 0 -- seconds left
local glad, still = 0, 0 -- seconds left of joy, seconds since it last moved
local squash, squashing = 0, 0 -- how flat it is, and how fast that changes: a spring
local smile, open = 0, 0
local grounded, falling = true, 0
local push = vec(0, 0, 0)

local function back_to_start(self)
    self.position, self.velocity = start, vec(0, 0, 0)
    dash, dash_again, dizzy, facing = 0, 0, 0, 0
end

function on_start(self)
    who = if self.name == "Pip Two" then 2 else 1
    look, start = self:find_child(`{self.name} Look`), self.position
    for i = 1, 5 do berries[i] = self:find_child(`{self.name} Berry {i}`) end
    alive = who * 0.9 -- they don't blink at the same time
    events.on("begin", function() back_to_start(self) end)
    events.on("home", function(whose) if whose == who then glad = 1.2 end end)
    events.on("fell", function(whose)
        if whose ~= who then return end
        back_to_start(self)
        dizzy = 0.6
    end)
    events.on("bumped", function(whose)
        if whose ~= who then return end
        local other = scene.find(if who == 1 then "Pip Two" else "Pip One")
        local away = self.position - other.position
        away = vec(away.x, 0, away.z + 0.001)
        push = vector.normalize(away) * 7
        self.velocity = push + vec(0, 5, 0)
        dizzy = 0.7
        squashing -= 6
        input.rumble(0.5, 0.8, 0.25)
    end)
end

local function go(self, dt)
    local move = vec(0, 0, 0)
    if game.state.playing and dizzy <= 0 then move = input.action_vector("move", who) end
    local speed = SPEED - 0.4 * game.state.carried[who] -- berries are heavy
    local now = self.velocity
    local want = vec(move.x * speed, 0, -move.y * speed)
    if dizzy > 0 then want = push end
    push *= math.max(0, 1 - 4 * dt)
    local up = now.y
    still = if vector.magnitude(move) > 0.1 or dash > 0 then 0 else still + dt
    if dizzy <= 0 and dash <= 0 and (still == 0 or still > 1) then -- where it goes, and after a while to whoever plays
        local to = if still == 0 then math.deg(math.atan2(want.x, want.z)) else 0
        local turn = (to - facing + 540) % 360 - 180
        facing += turn * math.min(1, dt * (if still == 0 then 14 else 5))
    end
    if game.state.playing and dizzy <= 0 then
        if grounded and input.action_pressed("jump", who) then
            up = JUMP
            squashing -= 7
            audio.play("Sounds/jump.wav", 0.4)
        end
        if dash_again <= 0 and input.action_pressed("bump", who) then
            dash, dash_again = 0.22, 0.9
            game.state.bumping[who] = true
            if vector.magnitude(want) > 0.5 then facing = math.deg(math.atan2(want.x, want.z)) end
            squashing += 5
        end
    end
    if dash_again < 0.5 then game.state.bumping[who] = false end -- until Garden finds it has hit, or this
    if dash > 0 then
        local a = math.rad(facing)
        want = vec(math.sin(a) * DASH, 0, math.cos(a) * DASH)
    end
    local k = math.min(1, dt * (if dash > 0 then 40 else 12))
    self.velocity = vec(now.x + (want.x - now.x) * k, up, now.z + (want.z - now.z) * k)
end

-- The shapes of its model: 0 is as it was made, 1 is that shape in full.
local function show(self, dt)
    local now = self.velocity
    local pace = math.sqrt(now.x ^ 2 + now.z ^ 2)
    local on_ground = self.CharacterController3D.onGround
    if on_ground and not grounded and falling < -3 then squashing += math.min(9, -falling) end -- it lands
    grounded, falling = on_ground, now.y
    if grounded and not game.state.playing and game.state.winner == who and game.state.two then -- it has won: little jumps
        self.velocity = vec(0, 5, 0)
    end

    phase += dt * pace * 2.6
    local rest = if grounded then 0.16 * math.sin(phase) * math.min(1, pace / 3) + 0.03 * math.sin(alive * 2.5) else -0.25
    squashing += ((rest - squash) * 220 - squashing * 14) * dt
    squash = math.clamp(squash + squashing * dt, -1, 1)
    look:set_morph("Squash", math.max(0, squash))
    look:set_morph("Stretch", math.max(0, -squash))

    glad -= dt
    local happy = glad > 0 or game.state.carried[who] > 0 or (not game.state.playing and game.state.winner ~= 3 - who)
    local wide = dizzy > 0 or not grounded or dash > 0
    smile += ((if happy and not wide then 1 else 0) - smile) * math.min(1, dt * 10)
    open += ((if wide then 1 else 0) - open) * math.min(1, dt * 16)
    look:set_morph("Smile", smile)
    look:set_morph("Open", open)
    alive += dt
    local blink = if dizzy > 0 then 0.6 else math.max(0, 1 - math.abs(alive % 2.9 - 0.1) * 12)
    look:set_morph("Blink", blink)

    look.rotation_3d = vec(0, facing + (if dizzy > 0 then dizzy * 900 else 0), 0)
    local top = 1 - 0.42 * math.max(0, squash) + 0.32 * math.max(0, -squash)
    for i, berry in berries do
        berry.active = i <= game.state.carried[who]
        local lean = 0.03 * i * math.min(1, pace / SPEED) -- the pile leans back as it runs
        local a = math.rad(facing)
        berry.local_position = vec(-math.sin(a) * lean * i, 1.48 * top + 0.27 * (i - 1), -math.cos(a) * lean * i)
    end
end

function on_update(self, dt)
    if dt == 0 then return end
    dash, dash_again, dizzy = dash - dt, dash_again - dt, dizzy - dt
    go(self, dt)
    show(self, dt)
end
