-- What someone carries, or what's in a chest or a shop. What there is at all is in a file of the project:
--   { "coin": { "name": "Coin", "stack": 999 },
--     "bread": { "name": "Bread", "stack": 10, "price": 4, "use": { "health": 20 } },
--     "hat": { "name": "Sun Hat", "wear": "head", "gives": { "shade": { "plus": 3 } } } }
-- `use` and `gives` go to the stats of the same object, when it has the package Stats and Abilities. Whatever else you write there, `about` gives back.
-- Other scripts: local bag = self:script("inventory"); bag.add("bread", 2)
-- Events, with this object: "inventory" when something changed, "item_used:bread", "item_worn:hat".
properties = {
    file = "Data/items.json",
    places = range(20, 1, 200, 1),
    starts_with = "", -- "coin 12, bread 2"
}

local me = nil
local all = {}
local held = {} -- by place: { id, count } or false
local worn = {} -- by where: { id, changes }

local function known(id) return all[id] or error("There's no item '" .. tostring(id) .. "' in " .. properties.file, 3) end
local function stack(id) return all[id].stack or 1 end
local function tell() events.emit("inventory", me) end
local function stats() return me:script("stats") end

-- As much as fits; gives back what doesn't.
local function put(id, count)
    for pass = 1, 2 do -- first to those that are there, then to empty places
        for i = 1, #held do
            if count <= 0 then return 0 end
            local there = held[i]
            if pass == 1 and there and there.id == id then
                local n = math.min(count, stack(id) - there.count)
                there.count += n
                count -= n
            elseif pass == 2 and not there then
                local n = math.min(count, stack(id))
                held[i] = { id = id, count = n }
                count -= n
            end
        end
    end
    return count
end

local function whole(count)
    count = count or 1
    if count < 0 or count % 1 ~= 0 then error("A count of items is a whole number, not " .. tostring(count), 3) end
    return count
end

function on_enable(self)
    if me then return end
    me = self
    all = json.decode(assets.read_text(properties.file))
    for i = 1, properties.places do held[i] = false end
    for id, count in properties.starts_with:gmatch("([%w_%.]+)%s*(%d*)") do
        known(id)
        put(id, tonumber(count) or 1)
    end
end

function about(id) return all[id] end

function count(id)
    local n = 0
    for _, there in held do
        if there and there.id == id then n += there.count end
    end
    return n
end

function has(id, n) return count(id) >= (n or 1) end

-- Gives back how many had no room: 0 when all are in.
function add(id, n)
    known(id)
    n = whole(n)
    local left = put(id, n)
    if left < n then tell() end
    return left
end

-- Whether as many as that fit.
function fits(id, n)
    known(id)
    local room = 0
    for _, there in held do
        if not there then room += stack(id) elseif there.id == id then room += stack(id) - there.count end
    end
    return room >= whole(n)
end

-- All of them, or none and false.
function remove(id, n)
    n = whole(n)
    if count(id) < n then return false end
    if n == 0 then return true end
    for i = #held, 1, -1 do
        local there = held[i]
        if n > 0 and there and there.id == id then
            local out = math.min(n, there.count)
            there.count -= out
            n -= out
            if there.count == 0 then held[i] = false end
        end
    end
    tell()
    return true
end

function places() return #held end

-- What's in a place: its id and how many. Nil for an empty one.
function at(place)
    local there = held[place]
    if there then return there.id, there.count end
    return nil
end

-- To another place: they join when they're the same, or change places. `n` left out: all of them.
function move(from, to, n)
    local a, b = held[from], held[to]
    if not a or b == nil or from == to then return false end
    n = math.min(whole(n or a.count), a.count)
    if b and b.id == a.id then n = math.min(n, stack(a.id) - b.count) end
    if n == 0 then return false end
    if b and b.id ~= a.id then
        if n < a.count then return false end
        held[from], held[to] = b, a
    else
        held[to] = { id = a.id, count = (if b then b.count else 0) + n }
        a.count -= n
        if a.count == 0 then held[from] = false end
    end
    tell()
    return true
end

-- To someone else's inventory: all that fits. Gives back how many went.
function give(other, id, n)
    n = math.min(whole(n), count(id))
    local theirs = other:script("inventory")
    if not theirs or n == 0 then return 0 end
    local went = n - theirs.add(id, n)
    remove(id, went)
    return went
end

-- Buys from someone: all or nothing. The price is the item's, or `price` for one. If it can't be, also why: "none", "money" or "room".
function buy(other, id, n, price, money)
    n, money = whole(n), money or "coin"
    local theirs = other:script("inventory")
    local cost = (price or known(id).price or 0) * n
    if not theirs or not theirs.has(id, n) then return false, "none" end
    if not has(money, cost) then return false, "money" end
    if not fits(id, n) or not theirs.fits(money, cost) then return false, "room" end
    remove(money, cost)
    theirs.add(money, cost)
    theirs.remove(id, n)
    add(id, n)
    return true
end

local function take_off(where)
    local was = worn[where]
    if not was then return end
    local s = stats()
    for _, change in was.changes do s.unmodify(change) end
    worn[where] = nil
end

local function put_on(id)
    local item, s, changes = all[id], stats(), {}
    for stat, change in item.gives or {} do
        if s and s.has(stat) then table.insert(changes, s.modify(stat, if type(change) == "number" then { plus = change } else change)) end
    end
    worn[item.wear] = { id = id, changes = changes }
end

-- Eats, drinks or puts on what's in a place. False when it's nothing to use.
function use(place)
    local there = held[place]
    if not there then return false end
    local id, item = there.id, all[there.id]
    if item.wear then
        local before = worn[item.wear]
        take_off(item.wear)
        there.count -= 1
        if there.count == 0 then held[place] = false end
        if before and put(before.id, 1) > 0 then -- no room for the other one: as it was
            if held[place] then there.count += 1 else held[place] = { id = id, count = 1 } end
            put_on(before.id)
            return false
        end
        put_on(id)
        tell()
        events.emit("item_worn:" .. id, me)
        return true
    end
    if not item.use then return false end
    local s = stats()
    if s and type(item.use) == "table" then s.apply(item.use) end
    there.count -= 1
    if there.count == 0 then held[place] = false end
    tell()
    events.emit("item_used:" .. id, me)
    return true
end

-- What's worn there ("head"), or nil.
function wears(where) return worn[where] and worn[where].id end

-- Back into the bag. False when it's full or there's nothing.
function undress(where)
    local was = worn[where]
    if not was or not fits(was.id, 1) then return false end
    take_off(where)
    put(was.id, 1)
    tell()
    return true
end

-- For a save file: json.encode(bag.saved()), and bag.restore(json.decode(text)).
function saved()
    local list, on = {}, {}
    for i = 1, #held do list[i] = if held[i] then `{held[i].id} {held[i].count}` else "" end
    for where, w in worn do on[where] = w.id end
    return { held = list, worn = on }
end

function restore(from)
    for where in worn do take_off(where) end
    for i = 1, #held do
        local id, n = (from.held[i] or ""):match("^(%S+) (%d+)$")
        held[i] = if id and all[id] then { id = id, count = tonumber(n) } else false
    end
    for _, id in from.worn or {} do
        if all[id] and all[id].wear then put_on(id) end
    end
    tell()
end
