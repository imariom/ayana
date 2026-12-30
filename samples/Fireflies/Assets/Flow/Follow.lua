-- Written by Flow from Follow.flow. Change the graph: what's changed here is lost. fa1d62a4b342c7b2

properties = {
    away = vec(0, 7.6, 9.4),  -- From what it looks at to where it stays
}

function on_late_update(self)
    -- Only part of the way, so that the garden stays in view
    self.position = scene.find_tag("Player").position * 0.55 + properties.away
end
