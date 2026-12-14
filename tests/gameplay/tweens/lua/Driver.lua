-- Tweens parity (tests/gameplay/tweens): the same as Driver.cs and Driver.cpp. Frames are 1/60 s; tweens move at the
-- start of each update, before on_update.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local box, coin, temp
local move, fade, bob, spin, glow, doomed

function on_start(self)
    box, coin, temp = scene.find("Box"), scene.find("Coin"), scene.find("Temp")
    move = tween.to(box, "position", vec(4, 0, 0), 1, {on_done = function() print(`parity: box arrived at frame {game.frame()}, x100 {r(box.position.x)}`) end})
    fade = tween.to(box, "SpriteRenderer.color.a", 0, 0.5, {delay = 0.5, ease = "in"})
    bob = tween.to(coin, "scale.y", 2, 0.25, {plays = 4, yoyo = true})
    spin = tween.to(coin, "rotation", 90, 1, {ease = "out", plays = 0})
    glow = tween.to(coin, "SpriteRenderer.brightness", 3, 2, {on_done = function() print(`parity: glow done at frame {game.frame()}`) end})
    doomed = tween.to(temp, "position.y", 10, 1, {on_done = function() print("parity: doomed tween called back (wrong)") end})
    print(`parity: running {tween.running(move)}, {tween.running(fade)}, unknown {tween.running(999999)}`)
    print(`parity: bad field fails {fails(function() tween.to(box, "colour", 1, 1) end)}, number for a vector fails {fails(function() tween.to(box, "position", 1, 1) end)}`)
    print(`parity: vector for a number fails {fails(function() tween.to(box, "rotation", vec(1, 0, 0), 1) end)}, bad ease fails {fails(function() tween.to(box, "rotation", 1, 1, {ease = "wobbly"}) end)}`)
    print(`parity: negative time fails {fails(function() tween.to(box, "rotation", 1, -1) end)}, .w of position fails {fails(function() tween.to(box, "position.w", 1, 1) end)}`)
    print(`parity: missing component fails {fails(function() tween.to(self, "SpriteRenderer.color.a", 1, 1) end)}, int field fails {fails(function() tween.to(box, "SpriteRenderer.order", 1, 1) end)}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 8 then print(`parity: frame 8 coin scale.y x100 {r(coin.scale.y)}`) end
    if f == 10 then temp:destroy() end
    if f == 11 then print(`parity: frame 11 doomed running {tween.running(doomed)}`) end
    if f == 30 then
        print(`parity: frame 30 box x100 {r(box.position.x)}, alpha x100 {r(box.SpriteRenderer.color.w)}`)
        print(`parity: finishing glow {tween.finish(glow)}, again {tween.finish(glow)}, brightness x100 {r(coin.SpriteRenderer.brightness)}`)
    end
    if f == 45 then
        print(`parity: frame 45 alpha x100 {r(box.SpriteRenderer.color.w)}, spin stopped {tween.stop(spin)}, rotation x100 {r(coin.rotation)}`)
    end
    if f == 61 then
        print(`parity: frame 61 move {tween.running(move)}, fade {tween.running(fade)}, bob {tween.running(bob)}, alpha {r(box.SpriteRenderer.color.w)}, coin scale.y x100 {r(coin.scale.y)}`)
        local again = tween.to(box, "position.x", 0, 0.1)
        print(`parity: stop_all on the box {tween.stop_all(box)}, running {tween.running(again)}`)
    end
    if f == 75 then
        print(`parity: frame 75 rotation x100 {r(coin.rotation)}, box x100 {r(box.position.x)}`)
        game.quit()
    end
end
