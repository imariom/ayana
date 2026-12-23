-- Where everything is heard from: at the explorer's head, but turned as the picture is, so that left is left.
local who

function on_start(self)
    who = scene.find("Explorer")
end

function on_late_update(self, dt)
    self.position = who.position + vec(0, 1.2, 0)
end
