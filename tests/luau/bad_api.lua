--!strict
-- Deliberate mistakes: ayana-luau-check must report them (ctest "luau_definitions_catch_errors").
function on_update(self: Entity, dt: number)
    scene.findd("Player")              -- no such function
    self.positon = vec(0, 0, 0)        -- misspelled property
    self:play("idle")                  -- a number is expected
    local s = self.SpriteRenderer
    if s then s.fps = "fast" end       -- a number is expected
    self.id = 3                        -- read-only
end
