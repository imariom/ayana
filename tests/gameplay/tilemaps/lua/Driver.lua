-- Tilemaps parity (tests/gameplay/tilemaps): the same as Driver.cs and Driver.cpp. The map sits at x 10, scaled 2:
-- cell (x, y) covers world x 10 + 2x to 12 + 2x.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local map, box

function on_start(self)
    map, box = scene.find("Map"), scene.find("Box")
    print(`parity: tile (0,0) {map:tile(0, 0)}, (9,9) {map:tile(9, 9)}, decor (2,3) {map:tile(2, 3, "Decor")}, ground count {map:tile_count()}`)
    print(`parity: bad layer fails {fails(function() map:tile(0, 0, "Sky") end)}, tile 32 fails {fails(function() map:set_tile(0, 0, 32) end)}, no tilemap fails {fails(function() self:tile(0, 0) end)}`)
    local cell = map:cell_at(vec(15.5, 1, 0))
    local center = map:cell_center(2, 0)
    print(`parity: (15.5,1) is cell ({cell.x},{cell.y}), cell (2,0) center x100 ({r(center.x)},{r(center.y)}), (9.9,-0.1) is cell ({map:cell_at(vec(9.9, -0.1, 0)).x},{map:cell_at(vec(9.9, -0.1, 0)).y})`)
    map:set_tile(5, 0, 2)
    print(`parity: set (5,0), count {map:tile_count()}, flood of 1s to 3 changed {map:flood_fill(0, 0, 3)}, (4,0) {map:tile(4, 0)}, (5,0) {map:tile(5, 0)}`)
    print(`parity: flood of empty decor space changed {map:flood_fill(2, 4, 6, "Decor")}, decor count {map:tile_count("Decor")}`)
    map:clear_tiles("Decor")
    map:fill_tiles(7, 0, 6, 0, 3)
    print(`parity: decor cleared {map:tile_count("Decor")}, filled to (7,0) {map:tile(7, 0)}, count {map:tile_count()}`)
    -- Terrains (D-222): tiles 0 to 8 of the 3 x 3 sheet are the corners, sides and middle of Grass.
    local land = scene.find("Land")
    local function row(y: number): string return `{land:tile(0, y)} {land:tile(1, y)} {land:tile(2, y)} {land:tile(3, y)}` end
    land:fill_terrain(3, 0, 0, 2, "Grass")
    print(`parity: grass rows {row(2)} / {row(1)} / {row(0)}, terrain '{land:terrain(1, 1)}', outside '{land:terrain(9, 9)}'`)
    land:set_terrain(3, 2, "")
    land:set_terrain(3, 1, "")
    land:set_terrain(3, 0, "")
    print(`parity: a column less {row(2)} / {row(1)} / {row(0)}, count {land:tile_count()}`)
    print(`parity: no such terrain fails {fails(function() land:set_terrain(0, 0, "Lava") end)}, no terrains fails {fails(function() map:set_terrain(0, 0, "Grass") end)}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 60 then
        print(`parity: frame 60 box on the tiles at y x100 {r(box.position.y)}`)
        map:fill_tiles(1, 0, 3, 0, -1)
        print(`parity: erased under it, count {map:tile_count()}`)
    end
    if f == 120 then
        print(`parity: frame 120 box fell through {box.position.y < 0}`)
        game.quit()
    end
end
