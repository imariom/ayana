-- 3D camera parity (tests/gameplay/camera3d): the same as Driver.cs and Driver.cpp. The screen is the headless 1920 x 1080.
-- Positions are printed x100, pixels as they are.
local function r(x: number): number return math.floor(x + 0.5) end
local function v(p: Vec3): string return `({r(p.x * 100)},{r(p.y * 100)},{r(p.z * 100)})` end
local function px(p): string return `({r(p.x)},{r(p.y)})` end
local function fails(fn): boolean return not pcall(fn) end
local function ray(x: number, y: number): string
    local hit = camera.screen_ray(vec(x, y))
    return `{v(hit.origin)} to {v(hit.direction)}`
end

function on_start(self)
    print(`parity: {camera.main().name}: middle {ray(960, 540)}, corner {ray(0, 0)}`)
    print(`parity: origin at {px(camera.world_to_screen(vec(0, 0, 0)))}, (2,1) at {px(camera.world_to_screen(vec(2, 1, 0)))}, behind {px(camera.world_to_screen(vec(0, 0, 20)))}`)
    local hit = camera.screen_ray(vec(1500, 200))
    print(`parity: and back {px(camera.world_to_screen(hit.origin + hit.direction * 7))}`)
    camera.main().rotation = 90
    print(`parity: on its side, (1,0) at {px(camera.world_to_screen(vec(1, 0, 0)))}, right of the middle {ray(1500, 540)}`)
    camera.main().rotation = 0
    camera.set_zoom(2)
    print(`parity: zoom 2, (1,0) at {px(camera.world_to_screen(vec(1, 0, 0)))}`)
    camera.set_zoom(1)
    camera.set_main(scene.find("Flat Camera"))
    print(`parity: {camera.main().name}: middle {ray(960, 540)}, corner {ray(0, 0)}`)
    print(`parity: (11,1) at {px(camera.world_to_screen(vec(11, 1, -5)))}, further off {px(camera.world_to_screen(vec(11, 1, -50)))}, behind {px(camera.world_to_screen(vec(11, 1, 5)))}`)
    camera.main().CameraComponent.enabled = false
    camera.set_main(nil)
    camera.main().CameraComponent.enabled = false
    print(`parity: without one it fails {fails(function() camera.screen_ray(vec(0, 0)) end)}`)
    game.quit()
end
