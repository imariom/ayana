-- Waiting parity (tests/gameplay/waiting): the same as Driver.cs and Driver.cpp.
function on_start(self)
    run(function()
        print(`parity: run starts at frame {game.frame()}`)
        wait(0.5)
        print(`parity: waited 0.5 s, frame {game.frame()}`)
        wait_frames(3)
        print(`parity: waited 3 frames, frame {game.frame()}`)
        wait_until(function() return game.frame() >= 40 end)
        print(`parity: waited until frame 40, frame {game.frame()}`)
        wait()
        print(`parity: waited a frame, frame {game.frame()}`)
        game.pause()
        wait(0.25)
        print(`parity: waited 0.25 s across a pause, frame {game.frame()}`)
        wait_frames(5)
        game.quit()
    end)
    print("parity: on_start goes on")
    run(function()
        wait_until(function() return true end)
        print(`parity: an already true condition doesn't wait, frame {game.frame()}`)
    end)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 20 then
        scene.find("Listener"):destroy()
    elseif f == 56 then
        game.resume()
    end
end
