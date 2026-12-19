-- Follows the explorer from behind and above, easing after it (Breeze, D-295).
function on_update(self, dt)
    local who = scene.find("Explorer")
    if not who then return end
    local target = who.position + vec(0.6, 1.4, 2.2)
    self.position = self.position + (target - self.position) * math.min(1, dt * 2.5)
    self:look_at(who.position + vec(0, 0.7, 0))
end
