-- Files and textures parity (tests/gameplay/files): the same as Manager.cs and Manager.cpp.
local function fails(what, f, ...)
    print(`parity: {what} fails {not pcall(f, ...)}`)
end

function on_start(self)
    local waves = assets.read_text("Data/waves.json")
    print(`parity: {#waves} letters, first {string.sub(waves, 1, 1)}`)
    print(`parity: {string.sub(assets.read_text("Data/shop.csv"), 1, 10)}`)
    print(`parity: {string.sub(assets.read_text("Localization/en.strings"), 1, 18)}`)
    print(`parity: exists {assets.exists("Data/shop.csv")} {assets.exists("Data/none.csv")}`)
    fails("a missing file", assets.read_text, "Data/none.csv")
    fails("a scene", assets.read_text, "Scenes/Main.scene")

    local map = texture.create("map", 8, 4)
    print(`parity: made {map}`)
    texture.fill(map, -2, 1, 5, 99, vector.create(1, 0, 0.2))
    texture.set_pixel("map", 7, 0, vector.create(0, 1, 0))
    texture.set_pixel(map, 8, 0, vector.create(1, 1, 1))
    for _, at in { { 0, 0 }, { 0, 1 }, { 2, 3 }, { 3, 3 }, { 7, 0 }, { 8, 0 } } do
        local c = texture.pixel(map, at[1], at[2])
        print(`parity: {at[1]} {at[2]} is {math.round(c.x * 10)} {math.round(c.y * 10)} {math.round(c.z * 10)}`)
    end
    fails("too large a texture", texture.create, "big", 5000, 4)
    fails("a texture without a name", texture.create, "", 4, 4)
    fails("drawing into none", texture.fill, "none", 0, 0, 1, 1, vector.create(1, 1, 1))
    print(`parity: removed {texture.remove(map)} {texture.remove(map)}`)
end

function on_update(self, dt)
    if game.frame() == 2 then game.quit() end
end
