-- Camera and screen parity (tests/gameplay/camera): the same as Driver.cs and Driver.cpp. The screen is the headless
-- 1920 x 1080; the main camera shows 11 units at 16 art pixels a unit, so 96 pixels a unit.
local function r(x: number): number return math.floor(x + 0.5) end
local function fails(fn): boolean return not pcall(fn) end
local function px(v): string return `({r(v.x)},{r(v.y)})` end

local second = false

function on_start(self)
    second = camera.zoom() ~= 1
    if second then
        print(`parity: after the load zoom x10 {r(camera.zoom() * 10)}, main {camera.main().name}, fade x10 {r(screen.fade_alpha() * 10)}`)
        return
    end
    print(`parity: main {camera.main().name}, screen {px(screen.size())}, zoom {camera.zoom()}`)
    print(`parity: (1,0) at {px(camera.world_to_screen(vec(1, 0, 0)))}, (0,1) at {px(camera.world_to_screen(vec(0, 1, 0)))}`)
    local w = camera.screen_to_world(vec(1056, 444, 0))
    print(`parity: (1056,444) is x100 ({r(w.x * 100)},{r(w.y * 100)})`)
    camera.set_zoom(2)
    print(`parity: zoom 2: (1,0) at {px(camera.world_to_screen(vec(1, 0, 0)))}, zoom 0 fails {fails(function() camera.set_zoom(0) end)}`)
    camera.set_zoom(1)
    camera.set_main(scene.find("Close Camera"))
    print(`parity: main {camera.main().name}, (10,0) at {px(camera.world_to_screen(vec(10, 0, 0)))}, (11,0) at {px(camera.world_to_screen(vec(11, 0, 0)))}`)
    print(`parity: a camera-less object fails {fails(function() camera.set_main(self) end)}`)
    camera.set_main(nil)
    print(`parity: back to {camera.main().name}, fading {screen.fading()}, fade {screen.fade_alpha()}`)
    camera.shake(0.5, 1)
    screen.fade(1, 0.5, vec(1, 1, 1))
    print(`parity: shaking {camera.shaking()}, fading {screen.fading()}`)
end

function on_update(self, dt)
    if second then
        game.quit()
        return
    end
    local f = game.frame()
    if f == 15 then print(`parity: frame 15 fade x10 {r(screen.fade_alpha() * 10)}, fading {screen.fading()}`) end
    if f == 30 then
        local c = camera.world_to_screen(vec(0, 0, 0))
        print(`parity: frame 30 shaking {camera.shaking()}, origin moved {c.x ~= 960 or c.y ~= 540}, fade {screen.fade_alpha()}, fading {screen.fading()}`)
    end
    if f == 60 then
        game.pause()
        screen.fade(0, 0.5)
        print(`parity: paused at {r(game.time() * 60)}, fading back`)
    end
    if f == 75 then print(`parity: frame 75 paused {game.paused()}, fade x10 {r(screen.fade_alpha() * 10)}, game time {r(game.time() * 60)}`) end
    if f == 95 then
        game.resume()
        print(`parity: frame 95 fade {screen.fade_alpha()}, fading {screen.fading()}`)
    end
    if f == 100 then
        print(`parity: frame 100 shaking {camera.shaking()}, origin at {px(camera.world_to_screen(vec(0, 0, 0)))}`)
        camera.set_zoom(1.5)
        camera.set_main(scene.find("Close Camera"))
        screen.fade(1, 0)
        scene.load("Scenes/Main.scene")
    end
end
