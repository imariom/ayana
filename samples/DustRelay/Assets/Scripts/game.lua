-- The rules. Only the host runs them: everyone reads the values it sets on this object and on the explorers.
properties = { minutes = 5 }

local CELLS = { vec(0, 0, 24), vec(-52, 0, 38), vec(48, 0, -36), vec(62, 0, 30), vec(-34, 0, -58), vec(-70, 0, -14), vec(22, 0, 70), vec(12, 0, -78), vec(-46, 0, 74), vec(84, 0, -8) }
local TENTS = { vec(-30, 0, 26), vec(36, 0, 6), vec(-18, 0, -36), vec(40, 0, 58) }
local heroes = {} -- by player: { it, air, away, help, at }
local cells = {}
local ground, wait = nil, 0

local function on_ground(x, z)
    return ground:terrain_point(vec(x, 0, z)) + vec(0, 0.1, 0)
end

local function flat(a, b)
    return math.sqrt((a.x - b.x) ^ 2 + (a.z - b.z) ^ 2)
end

local function add_cell(at)
    table.insert(cells, scene.instantiate("Prefabs/Cell.prefab", at))
end

local function home(slot) -- the first stands straight before the first cell
    local x = ({ 0, 2.2, -2.2, 4.4 })[(slot - 1) % 4 + 1]
    return on_ground(x, 7)
end

local function make(self, player)
    if heroes[player] then return end
    local used = {}
    for _, h in pairs(heroes) do used[h.slot] = true end
    local slot = 1
    while used[slot] do slot += 1 end
    local it = scene.instantiate("Prefabs/Explorer.prefab", home(slot))
    net.set_owner(it, player)
    net.set(it, "slot", slot)
    net.set(it, "air", 100)
    heroes[player] = { it = it, air = 100, away = 0, help = 0, at = it.position, slot = slot }
end

local function begin(self)
    for _, cell in cells do cell:destroy() end
    cells = {}
    for i = 1, net.player_count() do make(self, net.player_at(i)) end
    for _, h in pairs(heroes) do
        h.air, h.away, h.help = 100, 0, 0
        h.it.position = home(h.slot)
        net.set(h.it, "air", 100)
        net.set(h.it, "down", false)
        net.set(h.it, "carrying", false)
    end
    local needed = 3 + net.player_count()
    for i = 1, math.min(needed + 2, #CELLS) do add_cell(on_ground(CELLS[i].x, CELLS[i].z)) end
    net.set(self, "needed", needed)
    net.set(self, "done", 0)
    net.set(self, "left", properties.minutes * 60)
    net.set(self, "phase", "play")
    print("The storm is coming: " .. needed .. " cells to bring")
end

-- E: take the cell beside you, bring it to the relay, or put it down.
local function use(self, it)
    if net.get(self, "phase", "") ~= "play" or net.get(it, "down", false) then return end
    local who = net.player_name(net.owner(it))
    if not net.get(it, "carrying", false) then
        for i, cell in cells do
            if flat(cell.position, it.position) < 2.4 then
                table.remove(cells, i):destroy()
                net.set(it, "carrying", true)
                net.send_all("took", it)
                print(who .. " took a cell")
                return
            end
        end
        return
    end
    net.set(it, "carrying", false)
    if flat(it.position, vec(0, 0, 0)) > 7 then
        local ahead = -it.forward
        add_cell(on_ground(it.position.x + ahead.x, it.position.z + ahead.z))
        return
    end
    local done = net.get(self, "done", 0) + 1
    net.set(self, "done", done)
    net.send_all("brought", it)
    print(who .. " brought cell " .. done .. " of " .. net.get(self, "needed", 0))
    if done >= net.get(self, "needed", 0) then
        net.set(self, "phase", "won")
        net.send_all("over", true)
    end
end

function on_start(self)
    ground = scene.find("Desert")
    events.on("alone", function() begin(self) end) -- the menu's
    events.on("again", function() if net.is_host() then begin(self) end end)
    events.on("use", function(it) use(self, it) end)
    events.on("net_ready", function() if net.is_host() then begin(self) end end)
    events.on("net_player_joined", function(player)
        if not net.is_host() then return end
        print(net.player_name(player) .. " is here")
        make(self, player)
        if net.get(self, "phase", "") == "play" then -- one more to carry, one more to bring
            net.set(self, "needed", net.get(self, "needed", 0) + 1)
            for _, spot in CELLS do
                local free = flat(spot, vec(0, 0, 0)) > 30
                for _, cell in cells do free = free and flat(spot, cell.position) > 5 end
                if free then add_cell(on_ground(spot.x, spot.z)) break end
            end
        else
            begin(self)
        end
    end)
    events.on("net_player_left", function(player)
        local h = heroes[player]
        if not net.is_host() or not h then return end
        heroes[player] = nil -- the explorer leaves with them, but not what they carried
        if h.carrying then add_cell(on_ground(h.at.x, h.at.z)) end
    end)
end

local function breathe(self, h, storm, dt)
    local it, sheltered = h.it, flat(h.it.position, vec(0, 0, 0)) < 10
    h.at, h.carrying = it.position, net.get(it, "carrying", false)
    for _, tent in TENTS do sheltered = sheltered or flat(tent, it.position) < 5 end
    local helped = false
    for _, other in pairs(heroes) do
        if other ~= h and not net.get(other.it, "down", false) and flat(other.it.position, it.position) < 2.6 then helped = true end
    end
    net.set(it, "helped", helped)
    if net.get(it, "down", false) then
        h.away += dt
        h.help = if helped then h.help + dt else 0
        if h.help > 2 or h.away > 10 then
            if h.help <= 2 then it.position = home(h.slot) end -- nobody came: the relay's drone brings them back
            h.air, h.away, h.help = 60, 0, 0
            net.set(it, "down", false)
        end
    else
        h.air = math.clamp(h.air + (if sheltered then 20 else -(0.9 + storm * 1.5)) * dt, 0, 100)
        if h.air == 0 then
            net.set(it, "down", true)
            net.set(it, "carrying", false)
            if h.carrying then add_cell(on_ground(h.at.x, h.at.z)) end
            print(net.player_name(net.owner(it)) .. " is out of air")
        end
    end
    net.set(it, "air", math.ceil(h.air))
end

function on_update(self, dt)
    if not net.is_host() or net.get(self, "phase", "") ~= "play" then return end
    wait += dt
    if wait < 0.25 then return end
    local left = net.get(self, "left", 0) - wait
    for _, h in pairs(heroes) do breathe(self, h, 1 - left / (properties.minutes * 60), wait) end
    wait = 0
    net.set(self, "left", left)
    if left <= 0 then
        net.set(self, "phase", "lost")
        net.send_all("over", false)
    end
end
