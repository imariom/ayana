-- Coin.lua: bobs with a tween; the hero picks it up for a point. The same as Coin.cs and Coin.cpp.
local taken = false

function on_start(self)
    tween.to(self, "position.y", self.position.y + 0.15, 0.5, { plays = 0, yoyo = true, ease = "in_out" })
end

function on_trigger_enter(self, other)
    if taken or other.tag ~= "Player" then return end
    taken = true
    events.emit("points", 1)
    audio.play("Audio/coin.wav", 0.8)
    tween.stop_all(self)
    tween.to(self, "position.y", self.position.y + 1, 0.3, { ease = "out" })
    tween.to(self, "SpriteRenderer.color.a", 0, 0.3, { on_done = function() self:destroy() end })
end
