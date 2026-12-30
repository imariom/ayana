-- Written by Flow from Walk.flow. Change the graph: what's changed here is lost. 6ca39983f1537b20

properties = {
    speed = range(3.4, 1, 6, 0.1),  -- How fast you walk
}

stop = stop or 9
walking = walking or false
way = way or vec(0, 0, 0)

function on_update(self, dt)
    -- The arrows, WASD, or a gamepad's stick
    way = vec(input.action_vector("move").x, 0, -input.action_vector("move").y)
    if vector.magnitude(way) > 0.1 then
        -- The model looks the other way
        self:look_at(self.position - way)
        -- The lawn ends here
        if vector.magnitude(self.position + way * (dt * properties.speed)) < stop then
            self.position = self.position + way * (dt * properties.speed)
        end
        if not walking then
            self:play_clip("Walk")
            walking = true
        end
    else
        if walking then
            self:play_clip("Idle")
            walking = false
        end
    end
end
