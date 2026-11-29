--!strict
-- Uses the API with types: checked by ayana-luau-check in strict mode (ctest "luau_definitions", D-054).

local speed: number = 6

function on_update(self: Entity, dt: number)
    local x = input.axis("horizontal")
    self.velocity = vec(x * speed, self.velocity.y, 0)
    self.flip_x = x < 0
    local sprite = self.SpriteRenderer
    if sprite then
        sprite.fps = 12
        sprite.color = {x = 1, y = 1, z = 1, w = 1}
    end
    local body = self.RigidBody2D
    if body and body.type == "Dynamic" then
        self:apply_impulse(vec(0, 1, 0))
    end
    local coin: Entity? = scene.find("Coin (1)")
    if coin then
        coin:play(0, 4)
        coin:play(0, 4, 8)
        print("coin at", coin.position, coin.name, coin.id)
    end
    for _, slime in scene.find_all("Enemy") do
        slime:destroy()
    end
    local hit = physics.raycast(self.position, self.position + vec(0, -1, 0))
    if hit and hit.entity then
        warn(hit.entity.name, hit.fraction)
    end
    local copy = scene.spawn(self, vec(1, 2, 0))
    if copy then copy.tag = "Copy" end
    audio.play("Audio/coin.wav", 0.5)
    game.state.score = (game.state.score or 0) + 1
    local size: vector = game.view_size()
    log(size.x, time(), dt)
    if not self:has("Light") then self:add("Light") end
    self:remove("Light")
end
