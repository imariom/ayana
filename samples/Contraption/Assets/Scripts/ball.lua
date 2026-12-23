-- Rolls the ball: A and D, or left and right. Until one is pressed it finds its way by itself.
properties = {
    speed = 3.5,
    push = 40, -- the most force it rolls with
}

local lift
local by_itself = true
local done = 0

function on_start(self)
    lift = scene.find("Lift")
end

local function way(self)
    local x = self.position.x
    if x > 19.6 and x < 21.2 and lift.position.y < 2.8 then return (20.5 - x) * 2 end -- waits on the lift
    if x > 18 and x <= 19.6 and lift.position.y > 0 then return 0 end                 -- or for it
    return properties.speed
end

function on_fixed_update(self, dt)
    local move = 0
    if input.down("d") or input.down("right") then move = 1 end
    if input.down("a") or input.down("left") then move = move - 1 end
    if move ~= 0 then by_itself = false end
    local wanted = if by_itself then way(self) else move * properties.speed
    if by_itself or move ~= 0 then
        local force = math.clamp((wanted - self.velocity.x) * 16, -properties.push, properties.push)
        self:apply_force(vec(force, 0, 0))
    end
end

function on_update(self, dt)
    if self.position.x > 50 and done == 0 then print("The ball is through") end
    if self.position.x > 50 or self.position.y < -6 then done = done + dt end
    if done > 2 then scene.load(scene.current()) end
end
