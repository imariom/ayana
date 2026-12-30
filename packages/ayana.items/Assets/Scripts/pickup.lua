-- Something to pick up: whoever has an inventory and comes to its trigger collider gets it. Or call take(someone).
properties = {
    item = "coin",
    count = range(1, 1, 999, 1),
    by_touch = true, -- off: only with take()
    sound = "",
}

local me, left = nil, nil

function on_enable(self)
    me = self
    left = properties.count
end

-- What doesn't fit stays. Gives back how many were taken.
function take(who)
    local bag = who:script("inventory")
    if not bag or left == 0 then return 0 end
    local before = left
    left = bag.add(properties.item, left)
    if left == before then return 0 end
    if properties.sound ~= "" then audio.play(properties.sound) end
    if left == 0 then me:destroy() end
    return before - left
end

function on_trigger_enter(self, other)
    if properties.by_touch then take(other) end
end
