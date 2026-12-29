-- Multiplayer parity (tests/gameplay/net): the same as Driver.cs and Driver.cpp, at the server and at the player who joins.
local hero, seen, answered, looked, done

local function say(text) print("parity: " .. text) end
local function fails(f) return tostring(not pcall(f)) end

function on_start(self)
    say("host " .. tostring(net.is_host()) .. ", online " .. tostring(net.online()))
    events.on("net_ready", function(me)
        say("ready, it's me " .. tostring(me == net.player()) .. ", players " .. net.player_count() .. ", called '" .. net.player_name(me) .. "'")
    end)
    events.on("net_player_joined", function(p)
        if not net.is_host() then return end
        say("joined: " .. net.player_name(p) .. ", the last is them " .. tostring(net.player_at(net.player_count()) == p))
        hero = scene.instantiate("Prefabs/Hero.prefab", vec(1, 2, 0))
        net.set_owner(hero, p)
        net.set(hero, "health", 100)
        net.set(hero, "name", "Ann's")
        net.set(hero, "alive", true)
        net.set(hero, "home", vec(4, 5, 6))
        net.set(hero, "gone", 1)
        net.set(hero, "gone", nil)
    end)
    events.on("net_player_left", function(p)
        if not net.is_host() then return end
        say("left, still here " .. tostring(net.player_name(p) ~= "") .. ", their hero " .. tostring(hero.exists))
        hero = nil
        game.quit()
    end)
    events.on("net:ask", function(v)
        local from = net.sender()
        say("asked for " .. v .. " by the hero's owner " .. tostring(from == net.owner(hero)))
        net.send_to(from, "answer", 42)
        net.set(hero, "health", 70)
        net.send_all("look", hero)
    end)
    events.on("net:answer", function(v)
        say("answer " .. v .. " from " .. net.sender())
        answered = true
    end)
    events.on("net:look", function(e)
        say("look at " .. net.get(e, "name") .. " " .. e.name)
        looked = true
    end)
end

function on_fixed_update(self, dt)
    if net.is_host() and hero and net.get(hero, "turned") == nil and net.input(hero, "turn", vec(0, 0, 0)).y == 1 then
        say("they turn")
        net.set(hero, "turned", true)
    end
end

function on_update(self, dt)
    if net.is_host() or not net.online() or done then return end
    if not seen then
        hero = scene.find("Hero")
        if not hero then return end
        seen = true
        local home = net.get(hero, "home")
        say("hero of mine " .. tostring(net.mine(hero)) .. ", " .. net.get(hero, "name") .. ", health " .. net.get(hero, "health") .. ", alive "
            .. tostring(net.get(hero, "alive")) .. ", home " .. home.x .. home.y .. home.z .. ", gone " .. net.get(hero, "gone", "yes"))
        net.set(hero, "health", 1) -- the host's to say
        say("health is still " .. net.get(hero, "health"))
        net.set_input("turn", vec(0, 1, 0))
        net.send("ask", "color")
    elseif answered and looked and net.get(hero, "turned") and net.get(hero, "health") == 70 then
        done = true
        say("only the host makes objects " .. fails(function() scene.instantiate("Prefabs/Hero.prefab") end) .. ", loads scenes "
            .. fails(function() scene.load("Scenes/Main.scene") end) .. ", tells everyone " .. fails(function() net.send_all("x") end))
        net.leave()
        say("online " .. tostring(net.online()) .. ", host " .. tostring(net.is_host()) .. ", players " .. net.player_count())
        game.quit()
    end
end
