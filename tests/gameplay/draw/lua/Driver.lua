-- Debug drawing parity (tests/gameplay/draw): the same as Driver.cs and Driver.cpp. A shape drawn for one frame goes
-- at the next; one drawn for seconds stays that long (real time).
function on_start(self)
    print(`parity: enabled {draw.enabled()}, count {draw.count()}`)
    draw.line(vec(0, 0, 0), vec(3, 1, 0))
    draw.box(vec(1, 1, 0), vec(2, 1, 0), vec(0, 1, 0), 0.5, 30)
    draw.circle(vec(-2, 0, 0), 1.5, vec(1, 0, 0))
    draw.text(vec(0, 2, 0), "hello", vec(1, 1, 0), 1.2)
    print(`parity: after four, count {draw.count()}`)
    draw.cube(vec(0, 0, 0), vec(1, 2, 3), vec(1, 0, 0), 0, vec(0, 45, 0), true)
    draw.sphere(vec(0, 1, 0), 2, nil, 0.5)
    print(`parity: after the 3D ones, count {draw.count()}`)
end

function on_update(self, dt)
    local f = game.frame()
    if f == 1 or f == 31 or f == 80 then print(`parity: frame {f} count {draw.count()}`) end
    if f == 90 then
        draw.line(vec(0, 0, 0), vec(1, 0, 0))
        draw.line(vec(0, 0, 0), vec(0, 1, 0), nil, 5)
        print(`parity: frame 90 count {draw.count()}`)
        draw.clear()
        print(`parity: cleared, count {draw.count()}`)
        game.quit()
    end
end
