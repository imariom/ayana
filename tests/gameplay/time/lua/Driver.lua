-- Game time parity (tests/gameplay/time): the same as Driver.cs and Driver.cpp.
local frames = 0
local steps = 0 -- physics steps (on_fixed_update)
local stepsAtPause = 0

local function ms(seconds: number): number
    return math.floor(seconds * 1000 + 0.5)
end

function on_start(self)
    print(`parity: start frame {game.frame()} scale {ms(game.time_scale())} paused {game.paused()}`)
end

function on_fixed_update(self, step)
    steps += 1
end

function on_update(self, dt)
    frames += 1
    if game.frame() ~= frames then print(`parity: frame {game.frame()} in update {frames}`) end
    if dt ~= game.delta() then print(`parity: dt {dt} isn't game.delta() {game.delta()}`) end
    if frames == 10 then
        print(`parity: frame 10 dt {ms(dt)} unscaled {ms(game.unscaled_delta())} steps {steps}`)
        game.set_time_scale(0.5)
    elseif frames == 11 then
        print(`parity: slow dt {ms(dt)} unscaled {ms(game.unscaled_delta())} scale {ms(game.time_scale())}`)
    elseif frames == 20 then
        game.pause()
        print(`parity: pausing, paused {game.paused()}, steps {steps}`)
    elseif frames == 21 then
        stepsAtPause = steps -- frame 20 stepped before the pause applied
        print(`parity: paused {game.paused()} dt {ms(dt)} unscaled {ms(game.unscaled_delta())} scale {ms(game.time_scale())}`)
    elseif frames == 25 then
        print(`parity: steps while paused {steps - stepsAtPause}, game time {ms(game.time())}`)
        game.resume()
    elseif frames == 26 then
        print(`parity: resumed {not game.paused()} dt {ms(dt)}`)
    elseif frames == 30 then
        game.set_time_scale(1)
    elseif frames == 40 then
        print(`parity: quitting at game time {ms(game.time())}, steps {steps}`)
        game.quit()
    elseif frames > 40 then
        print("parity: still running after game.quit()")
    end
end
