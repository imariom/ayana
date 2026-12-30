-- Chance parity (tests/gameplay/chance): the same as Driver.cs and Driver.cpp.
function on_start(self)
    print("parity: numbers " .. text.number(3) .. " " .. text.number(2.5) .. " " .. text.number(-0.0001) .. " " .. text.number(1234567.891, 1) .. " " .. text.number(2 / 3) .. " " .. text.number(0.5, 0))
    print("parity: vector " .. text.vector(vec(1, 2.5, -0.25)))
    print("parity: too many decimals fail " .. tostring(not pcall(text.number, 1, 12)))
    for i = 1, 5 do
        print("parity: " .. text.number(game.random()) .. " " .. text.number(game.random(-5, 5)) .. " " .. text.number(game.random_int(1, 6)))
    end
    local door = scene.find("Door")
    print("parity: called " .. tostring(door:call("open_door")) .. " " .. tostring(door:call("OpenDoor")) .. " " .. tostring(door:call("openDoor")))
    print("parity: nothing by that name " .. tostring(door:call("close")))
end
