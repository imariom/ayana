-- Analytics parity (tests/gameplay/analytics): the same as Driver.cs and Driver.cpp.
local function fails(fn): boolean return not pcall(fn) end

function on_start(self)
    print(`parity: ask {analytics.should_ask()}, {analytics.consent()}`)
    analytics.event("before")
    analytics.set_consent(true)
    print(`parity: ask {analytics.should_ask()}, {analytics.consent()}`)
    analytics.event("level_done", "Cave", 42.5)
    analytics.event("died")
    print(`parity: no name fails {fails(function() analytics.event("") end)}, a number that isn't one fails {fails(function() analytics.event("x", "", 0/0) end)}`)
    analytics.set_consent(false)
    print(`parity: ask {analytics.should_ask()}, {analytics.consent()}`)
    game.quit()
end
