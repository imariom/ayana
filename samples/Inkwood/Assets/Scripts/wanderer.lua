-- The wanderer: walks, jumps, and puts each foot where the ground is (Inkwood, D-378). No walk is drawn anywhere: a foot stays where it was put until the
-- body has gone past it, and then swings to its next place. The knees follow by inverse kinematics, and so does the arm with the lantern.
properties = { speed = 3.2, jump = 8.5 }

local STRIDE = 1.15 -- how far the body goes while both feet take a step
local ANKLE = 0.08 -- the end of the shin is this much above the sole
local TALL = 0.75 -- from the body's middle to the ground

local figure, light
local was, still, walks = nil, 1, false -- where it was, for how long it hasn't got anywhere, and so whether it walks
local way, gone, sunk = 1, 0, 0 -- where it looks, how far it has walked, and how much lower the hips are
local feet = { { bone = "shin-front", after = 0, side = 0.13 }, { bone = "shin-back", after = 0.5, side = -0.13 } }
local hand = vec(0.4, 0, 0) -- where the lantern's hand is, from the body's middle

local function ground(self, x)
    local from = vec(x, self.position.y + 0.5, 0)
    local hit = physics.raycast(from, from - vec(0, 2.2, 0), self)
    return hit and hit.point.y < self.position.y - TALL + 0.5 and hit.point.y or nil -- what's higher is a wall
end

function on_start(self)
    game.state.found = 0
    figure = scene.find("Figure")
    light = scene.find("Lantern Light")
    for _, foot in feet do foot.at = self.position + vec(foot.side, -TALL, 0) end
end

-- Where a foot is now: standing, on its way to its next place, or hanging in the air.
local function step(self, foot, moving, on_ground, dt)
    local part = (gone / STRIDE + foot.after) % 1
    if not on_ground then
        local hang = self.position + vec(foot.side * 1.6 * way, -TALL + 0.16 + (foot.after > 0 and 0.12 or 0), 0)
        foot.at = foot.at + (hang - foot.at) * math.min(1, dt * 14)
        foot.from = nil
        return
    end
    if not moving then
        local x = self.position.x + foot.side
        local y = ground(self, x) or self.position.y - TALL
        foot.at = foot.at + (vec(x, y, 0) - foot.at) * math.min(1, dt * 10)
        foot.from = nil
    elseif part < 0.5 then -- it stands
        if foot.from then
            foot.at = vec(foot.at.x, ground(self, foot.at.x) or foot.at.y, 0)
            foot.from = nil
        end
        local behind = (self.position.x - foot.at.x) * way
        if behind > STRIDE * 0.6 or behind < -STRIDE * 0.6 then foot.at = vec(self.position.x, ground(self, self.position.x) or foot.at.y, 0) end
    else -- it swings, over what's in its way
        foot.from = foot.from or foot.at
        local t = (part - 0.5) * 2
        local x = self.position.x + way * STRIDE * (0.25 + (1 - t) * 0.5)
        local y = ground(self, x) or self.position.y - TALL
        local smooth = t * t * (3 - 2 * t)
        foot.at = foot.from + (vec(x, y, 0) - foot.from) * smooth + vec(0, 0.24 * math.sin(math.pi * t), 0)
    end
end

function on_update(self, dt)
    local move, body = input.axis("horizontal"), self.CharacterController2D
    local up = self.velocity.y
    if body.onGround and (input.pressed("space") or input.pressed("w") or input.pressed("up")) then up = properties.jump end
    self.velocity = vec(move * properties.speed, up, 0)
    if move ~= 0 then
        local to = move > 0 and 1 or -1
        if to ~= way then
            way = to
            figure.flip_x = way < 0
        end
    end
    if self.position.y < -7 then -- into the ravine
        self.velocity = vec(0, 0, 0)
        self.position = vec(37, 3, 0)
    end
end

-- After everything has moved, as the bones reach for places in the world.
function on_late_update(self, dt)
    local on_ground, far = self.CharacterController2D.onGround, math.abs(self.position.x - (was or self.position.x))
    was = self.position.x
    still = far > 0.002 and 0 or still + dt -- a fast screen has frames in which nothing moves
    walks = input.axis("horizontal") ~= 0 and still < 0.1
    if walks and on_ground and far < 1 then gone += far end
    local lowest = 0
    for _, foot in feet do
        step(self, foot, walks, on_ground, dt)
        if on_ground then lowest = math.min(lowest, foot.at.y - (self.position.y - TALL)) end
    end
    -- On a slope the hips go down until the lower foot can stand.
    sunk = sunk + (math.clamp(lowest, -0.3, 0) - sunk) * math.min(1, dt * 10)
    figure.local_position = vec(0, -TALL + sunk + (walks and on_ground and 0.03 * math.cos(gone / STRIDE * math.pi * 4) or 0), 0)
    local knee = self.position + vec(way * 3, -0.2, 0)
    for _, foot in feet do figure:reach_for(foot.bone, foot.at + vec(0, ANKLE, 0), 1, knee) end

    -- The lantern goes to the nearest firefly in reach, or hangs before the wanderer.
    local rest = self.position + vec(way * 0.42, 0.12 + 0.03 * math.sin(gone * 5), 0)
    local to, nearest, eyes = rest, 1.9, nil
    for _, fly in scene.find_all("Firefly") do
        local far = vector.magnitude(fly.position - self.position)
        if far < nearest then to, nearest = fly.position, far end
        if far < 5 and not eyes then eyes = fly.position end
    end
    hand = hand + (to - self.position - hand) * math.min(1, dt * 7)
    figure:reach_for("fore-front", self.position + hand, 1, self.position + vec(-way * 0.5, -1.5, 0))
    figure:look_toward("head", eyes or self.position + vec(way * 4, 0.6, 0), 0.8, 30)
    local tip = figure:joint_position("lantern") or self.position + hand
    local elbow = figure:joint_position("fore-front")
    if elbow then -- it hangs straight down, however the arm is
        figure:turn_bone("lantern", -math.deg(math.atan2(tip.y - elbow.y, (tip.x - elbow.x) * way)))
    end
    light.position = tip - vec(0, 0.06, 0)
    game.state.lantern = tip

    -- The scarf blows back, the more the faster it goes.
    local wind, t = math.abs(self.velocity.x) / properties.speed, game.time()
    for i = 1, 4 do
        figure:turn_bone("scarf-" .. i, (i == 1 and 48 or 8) * (1 - wind) + (6 + 10 * wind) * math.sin(t * (3 + 5 * wind) - i * 0.9))
    end
end
