-- The parity basics (tests/gameplay/basics): the same as Driver.cs and Driver.cpp.
local frames = 0

function on_start(self)
    self.position = vec(1, 2, 0)
    local template = scene.find("Template")
    print("parity: start " .. self.name .. ", template active " .. tostring(template.active))
end

function on_update(self, dt)
    frames += 1
    if frames == 10 then
        local copy = scene.spawn(scene.find("Template"), vec(3, 0, 0))
        copy.tag = "spawned"
        print("parity: spawned " .. copy.name)
    elseif frames == 20 then
        self.rotation = 45
        print("parity: rotated")
    elseif frames == 30 then
        print("parity: spawned count " .. #scene.find_all("spawned"))
        self.tag = "done"
    end
end
