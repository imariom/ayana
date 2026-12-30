-- The caravan: it waits far away, and comes along the road once it has seen the beacon.
local ROAD = { vec(-80, 0, -52), vec(-40, 0, -44), vec(-16, 0, -22), vec(-9, 0, -9) }
local ground, wagons, gone = nil, {}, -1

local function at(way) -- so far along the road
    for i = 1, #ROAD - 1 do
        local a, b = ROAD[i], ROAD[i + 1]
        local long = vector.magnitude(b - a)
        if way <= long or i == #ROAD - 1 then
            local p = a + (b - a) * math.clamp(way / long, 0, 1)
            return ground:terrain_point(vec(p.x, 0, p.z)), (b - a) / long
        end
        way -= long
    end
end

local function whole()
    local n = 0
    for i = 1, #ROAD - 1 do n += vector.magnitude(ROAD[i + 1] - ROAD[i]) end
    return n
end

local function place()
    for i, wagon in wagons do
        local p, way = at(math.max(gone - (i - 1) * 5.5, 0))
        wagon.position = p + vec(0, 0.1, 0)
        wagon:look_at(wagon.position + way)
    end
end

function on_enable(self)
    ground = scene.find("Desert")
    for i = 1, 3 do wagons[i] = self:find_child("Wagon " .. i) end
end

function arrive(at_once)
    for _, wagon in wagons do wagon.active = true end
    gone = if at_once then whole() else whole() - 62
    place()
end

function on_update(self, dt)
    if gone < 0 or gone >= whole() then return end
    gone = math.min(gone + dt * 4, whole())
    place()
end
