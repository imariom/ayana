-- Chance parity: what Driver calls.
local times = 0

function open_door(self, sender)
    times += 1
    print("parity: " .. self.name .. " opens, time " .. text.number(times))
end
