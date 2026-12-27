-- Levels parity (tests/gameplay/levels): the same as Driver.cs and Driver.cpp.
local function r(x: number): number return math.floor(x * 10000 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end
local function p(c): string return c and `({c.x},{c.y})` or "none" end

function on_start(self)
    local map, land = scene.find("Map"), scene.find("Land")
    levels.start("dungeon", 48, 24, 2026)
    local n = levels.rooms("dungeon", 6, 4, 8)
    local room = levels.room("dungeon", 1)
    local doors = levels.replace("dungeon", "#,#/?.?", "#+#/???")
    print(`parity: {n} rooms, the first at ({room.x},{room.y}) of {room.width} x {room.height}, room 99 is there {levels.room("dungeon", 99) ~= nil}, {doors} doors`)
    print(`parity: {levels.text("dungeon")}`)
    print(`parity: chance {r(levels.random("dungeon"))} {levels.random_int("dungeon", 1, 6)} {levels.random_int("dungeon", 1, 6)}, a floor {p(levels.pick("dungeon"))}, the way out {p(levels.farthest("dungeon", room.x, room.y))}, no x {p(levels.pick("dungeon", "x"))}`)
    levels.start("cave", 40, 20, -5)
    levels.caves("cave", 0.52)
    print(`parity: joined {levels.connect("cave", ",", 6)}`)
    levels.noise("cave", "~", 0.55, 6, ".")
    print(`parity: {levels.text("cave")}`)
    print(`parity: noise x10000 {r(levels.noise_at(3.25, -7.5))} {r(levels.noise_at(3.25, -7.5, 9, 4, 1))}`)
    levels.start("small", 6, 4, 1, ".")
    levels.write("small", 1, 1, "ab?/cd")
    levels.set("small", 5, 3, "z")
    print(`parity: '{levels.get("small", 1, 2)}' '{levels.get("small", 3, 2)}' '{levels.get("small", 5, 3)}' outside '{levels.get("small", 6, 0)}', dots {levels.count("small", ".")}`)
    print(`parity: once unturned {levels.replace("small", ".z", "yx", 1, 1, false)} '{levels.get("small", 4, 3)}{levels.get("small", 5, 3)}'`)
    print(`parity: laid {map:lay_tiles("dungeon", "#", 5)} walls, {map:lay_tiles("dungeon", "+", 7, 10, 0, "Decor")} doors, wall {map:tile(0, 0)}, floor {map:tile(room.x, room.y)}, decor {map:tile_count("Decor")}`)
    print(`parity: laid {land:lay_terrain("small", ".", "Grass", 1, 1)} grass, '{land:terrain(1, 1)}' {land:tile(1, 1)}, beside it '{land:terrain(2, 2)}'`)
    print(`parity: no plan fails {fails(function() levels.rooms("none", 3) end)}, two marks fail {fails(function() levels.set("small", 0, 0, "ab") end)}, sizes that differ fail {fails(function() levels.replace("small", "..", ".") end)}, too large fails {fails(function() levels.start("big", 5000, 5000, 1) end)}, no tile 99 {fails(function() map:lay_tiles("small", ".", 99) end)}`)
    game.quit()
end
