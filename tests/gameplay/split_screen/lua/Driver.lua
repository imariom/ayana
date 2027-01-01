-- Split screen parity (tests/gameplay/split_screen): the same as Driver.cs and Driver.cpp. The screen is the headless 1920 x 1080.
-- Positions are printed x100, pixels as they are.
local function r(x: number): number return math.floor(x + 0.5) end
local function v(p: Vec3): string return `({r(p.x * 100)},{r(p.y * 100)},{r(p.z * 100)})` end
local function px(p): string return `({r(p.x)},{r(p.y)})` end
local function fails(fn): boolean return not pcall(fn) end
local function at(x: number, y: number): string return camera.at(vec(x, y)).name end

function on_start(self)
    local left, right = scene.find("Main Camera"), scene.find("Flat Camera")
    print(`parity: one camera: {at(100, 540)}, {at(1800, 540)}`)
    left.CameraComponent.screenSize = vec(0.5, 1)
    right.CameraComponent.screenPosition = vec(0.5, 0)
    right.CameraComponent.screenSize = vec(0.5, 1)
    print(`parity: two: {at(100, 540)}, {at(959, 540)}, {at(960, 540)}, main {camera.main().name}`)
    print(`parity: middles {v(camera.screen_ray(vec(480, 540)).direction)}, {v(camera.screen_ray(vec(1440, 540)).origin)}, corner {v(camera.screen_ray(vec(960, 0)).origin)}`)
    print(`parity: main (0,0) at {px(camera.world_to_screen(vec(0, 0, 0)))}, right (10,0) at {px(camera.world_to_screen(vec(10, 0, -5), right))}, outside {px(camera.world_to_screen(vec(0, 0, -5), right))}`)
    local hit = camera.screen_ray(vec(700, 200))
    print(`parity: and back {px(camera.world_to_screen(hit.origin + hit.direction * 7, left))}`)
    left.CameraComponent.screenSize = vec(1, 1)
    print(`parity: one over the other: {at(959, 540)}, {at(960, 540)}, main (0,0) at {px(camera.world_to_screen(vec(0, 0, 0)))}`)
    print(`parity: no camera fails {fails(function() camera.world_to_screen(vec(0, 0, 0), self) end)}`)
    left.CameraComponent.enabled = false
    right.CameraComponent.mode = "Orthographic2D"
    right.CameraComponent.screenPosition = vec(0, 0)
    right.CameraComponent.screenSize = vec(1, 1)
    right.CameraComponent.resolution = vec(300, 200)
    print(`parity: 300 x 200 in the middle: (10,0) at {px(camera.world_to_screen(vec(10, 0, 0)))}, (11,1) at {px(camera.world_to_screen(vec(11, 1, 0)))}, corner {v(camera.screen_to_world(vec(210, 40)))}`)
    game.quit()
end
