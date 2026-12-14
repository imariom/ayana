-- Waiting parity (tests/gameplay/waiting): the same as Listener.cs and Listener.cpp.
function on_start(self)
    run(function()
        while true do
            wait(0.25)
            print(`parity: listener tick at frame {game.frame()}`)
        end
    end)
end
