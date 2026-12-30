-- Objects parity (tests/gameplay/objects): the same as Driver.cs and Driver.cpp.
local function r(x: number): number return math.floor(x + 0.5) end
local function where(e): string
    local p = e.position
    return `({r(p.x)},{r(p.y)})`
end
local function parentName(e): string
    local p = e.parent
    return if p ~= nil then p.name else "none"
end

local bullets
local first, pooled

function on_start(self)
    local b = scene.instantiate("Prefabs/Bullet.prefab", vec(1, 2, 0), 90)
    print(`parity: instantiated {b.name} at {where(b)} turned {r(b.rotation)} trail {b:find_child("Trail") ~= nil} parent {parentName(b)} children {#b:children()} first {b:children()[1].name} its own {#b:children()[1]:children()}`)
    print(`parity: missing prefab fails {not pcall(scene.instantiate, "Prefabs/Missing.prefab")}`)
    print(`parity: a scene isn't a prefab {not pcall(scene.instantiate, "Scenes/Main.scene")}`)
    local holder = scene.find("Holder")
    local c = scene.instantiate("Prefabs/Bullet.prefab", nil, nil, holder)
    print(`parity: {c.name} under {parentName(c)} at {where(c)}`)
    c:set_parent()
    print(`parity: {c.name} moved to {parentName(c)} at {where(c)}`)
    holder:set_parent(c)
    local cycle = not pcall(function() c:set_parent(holder) end)
    local itself = not pcall(function() c:set_parent(c) end)
    print(`parity: holder under {parentName(holder)}, cycle fails {cycle}, itself fails {itself}`)
    print(`parity: sprites {#scene.find_with("SpriteRenderer")}, unknown fails {not pcall(scene.find_with, "Nope")}`)
    print(`parity: negative delay fails {not pcall(function() b:destroy(-1) end)}`)
    b:destroy(0.25)
    first = b
    bullets = pool.new("Prefabs/Bullet.prefab")
end

function on_update(self, dt)
    local f = game.frame()
    if f == 1 then
        pooled = bullets:get(vec(5, 0, 0))
        print(`parity: pool made {pooled.name} at {where(pooled)}, available {bullets:available()}`)
    elseif f == 2 then
        bullets:release(pooled)
        bullets:release(pooled)
        print(`parity: released, active {pooled.active}, available {bullets:available()}`)
    elseif f == 4 then
        local again = bullets:get(vec(6, 0, 0))
        print(`parity: pool gave back the same {again == pooled} at {where(again)}, active {again.active}, available {bullets:available()}`)
    elseif f == 5 then
        local sparks = pool.new(scene.find("Spark"))
        local s = sparks:get(vec(0, 7, 0))
        print(`parity: spark copy {s.name} active {s.active} at {where(s)}`)
    elseif f == 20 then
        print(`parity: first bullet exists {first.exists}`)
        pooled:destroy()
    elseif f == 21 then
        print(`parity: pooled exists {pooled.exists}, available {bullets:available()}`)
        bullets:release(pooled)
        local n = bullets:get()
        print(`parity: pool made a new one {n ~= pooled} at {where(n)}`)
    elseif f == 25 then
        game.quit()
    end
end
