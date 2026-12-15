-- Pebble.lua: thrown by the hero; knocks out the first slime it touches, and breaks on the ground. The same as
-- Pebble.cs and Pebble.cpp.
local done = false

function on_start(self)
    self:destroy(1.5)
end

function on_trigger_enter(self, other)
    if done then return end
    if other.tag == "Enemy" then
        done = true
        print(`game: a pebble knocked out {other.name} at frame {game.frame()}`)
        audio.play("Audio/hit.wav", 0.6, 1.4)
        events.emit("points", 5)
        other:destroy()
        self:destroy()
    elseif other.tag == "Ground" then
        done = true
        self:destroy()
    end
end
