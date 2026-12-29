-- The network check's game (checks/WorkflowChecks.cpp): each player gets a hero, and says so.
function on_start(self)
    events.on("net_player_joined", function(p) if net.is_host() then make(p) end end)
    events.on("net_ready", function(me)
        print("I am " .. me)
        if net.is_host() then for i = 1, net.player_count() do make(net.player_at(i)) end end
    end)
end
function make(p)
    local hero = scene.instantiate("Prefabs/TogetherHero.prefab", vec(p, 0, 0))
    net.set_owner(hero, p)
end
function on_update(self, dt)
    if not self_told and not net.is_host() and net.online() and scene.find("OnlyOnScreen") then
        self_told = true
        net.send("unsaved", true)
    end
end
