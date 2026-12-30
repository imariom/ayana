local STATS, BAG = "Packages/ayana.stats/Scripts/stats.lua", "Packages/ayana.items/Scripts/inventory.lua"

function test(self)
    local me, box = scene.spawn(scene.find("Blank")), scene.spawn(scene.find("Blank"))
    local stats, bag, chest = me:add_script(STATS), me:add_script(BAG), box:add_script(BAG)
    local told, used, wore = 0, nil, nil
    events.on("inventory", function(who) if who == me then told += 1 end end)
    events.on("item_used:bread", function(who) used = who end)
    events.on("item_worn:hat", function(who) wore = who end)

    same(bag.places(), 20, "places")
    same(bag.add("bread", 7), 0, "all fit")
    same(told, 1, "told once")
    local id, n = bag.at(1)
    check(id == "bread" and n == 3, "a full stack")
    same(select(2, bag.at(3)), 1, "the rest")
    same(bag.count("bread"), 7, "all of them")
    check(not bag.remove("bread", 8) and bag.count("bread") == 7, "all or nothing")
    check(bag.remove("bread", 5), "five out")
    same(bag.count("bread"), 2, "two left")
    check(not pcall(bag.add, "bred", 1), "a mistyped item is an error")
    check(not pcall(bag.add, "bread", 1.5), "no half bread")
    same(bag.add("hat", 30), 11, "only so many places") -- 20 less one with bread
    check(not bag.fits("coin", 1) and bag.fits("bread", 1), "a stack has room when no place has")
    check(bag.remove("hat", 18), "out again")

    -- Moving.
    bag.add("bread", 1) -- 3 in one place
    local from
    for i = 1, 20 do if bag.at(i) == "bread" then from = i end end
    check(bag.at(20) == nil or from == 20, "the last is free")
    check(bag.move(from, 15, 1), "one apart")
    same(select(2, bag.at(15)), 1, "it's there")
    check(bag.move(15, from), "and back")
    same(select(2, bag.at(from)), 3, "joined")
    local hat
    for i = 1, 20 do if bag.at(i) == "hat" then hat = i end end
    check(bag.move(hat, from), "they change places")
    check(bag.at(hat) == "bread" and bag.at(from) == "hat", "so they did")
    check(not bag.move(17, 18), "nothing to move")
    check(not bag.move(hat, 99), "nowhere to move it")

    -- Using and wearing.
    check(bag.use(hat), "eaten")
    same(stats.get("health"), 70, "it's good for health")
    check(used == me and bag.count("bread") == 2, "one less")
    check(bag.use(from) and wore == me, "the hat's on")
    same(bag.wears("head"), "hat", "on the head")
    same(stats.get("shade"), 4, "it gives shade")
    same(bag.count("hat"), 0, "not in the bag")
    bag.add("hood")
    for i = 1, 20 do if bag.at(i) == "hood" then bag.use(i) break end end
    same(stats.get("shade"), 5, "the hood instead")
    same(bag.count("hat"), 1, "the hat is back in the bag")
    local text = json.encode(bag.saved())
    check(bag.undress("head"), "off")
    same(stats.get("shade"), 1, "as it was")
    check(not bag.undress("head"), "nothing's left to take off")
    bag.remove("hood")
    bag.restore(json.decode(text))
    check(bag.wears("head") == "hood" and stats.get("shade") == 5 and bag.count("bread") == 2 and bag.count("hood") == 0, "from the save")

    -- Giving and trading.
    same(bag.give(box, "bread", 5), 2, "what there is")
    same(chest.count("bread"), 2, "in the chest")
    local ok, why = bag.buy(box, "bread")
    check(not ok and why == "money", "no money")
    bag.add("coin", 9)
    check(bag.buy(box, "bread", 2), "bought")
    check(bag.count("coin") == 1 and chest.count("coin") == 8 and bag.count("bread") == 2 and chest.count("bread") == 0, "both have what they should")
    ok, why = bag.buy(box, "hat")
    check(not ok and why == "none", "it has none")

    -- Picking up.
    local thing = scene.spawn(scene.find("Blank"))
    local pickup = thing:add_script("Packages/ayana.items/Scripts/pickup.lua")
    same(pickup.take(me), 1, "a coin")
    same(bag.count("coin"), 2, "in the bag")
    wait(0)
    check(not thing.exists, "it's gone")
    done()
end
