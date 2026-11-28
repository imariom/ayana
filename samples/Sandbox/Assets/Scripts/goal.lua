-- goal.lua: the door at the end of the level. Shows "CLEAR!" and restarts.

local cleared = false
local timer = 0

function on_trigger_enter(self, other)
    if cleared or not other or other.tag ~= "Player" then return end
    cleared = true
    timer = 3.0
    local banner = scene.find("Clear Banner")
    if banner then banner.active = true end
    audio.play("Audio/coin.wav", 1.0, 1.5)
    print("Level clear! Score: " .. (game.state.score or 0))
end

function on_update(self, dt)
    if not cleared then return end
    timer = timer - dt
    if timer <= 0 then game.restart() end
end
