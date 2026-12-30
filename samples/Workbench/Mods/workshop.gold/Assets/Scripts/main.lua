-- One more kind of parcel. Any bin takes it, for five points.
function on_start(self)
    scene.find("Game"):script("game").add_kind({ name = "Gold", prefab = "Mods/workshop.gold/Prefabs/Gold.prefab", points = 5 })
end
