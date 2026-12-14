-- Settings and localization parity (tests/gameplay/settings): the same as Driver.cs and Driver.cpp. English is the
-- default language; Portuguese lacks some keys.
local function fails(fn): boolean return not pcall(fn) end
local function r(v): string return `{math.floor(v.x)}x{math.floor(v.y)}` end

function on_start(self)
    print(`parity: fullscreen {display.fullscreen()}, resolution {r(display.resolution())}, vsync {display.vsync()}, cap {display.frame_rate_cap()}`)
    display.set_resolution(1280, 720)
    display.set_vsync(false)
    display.set_frame_rate_cap(30)
    display.set_fullscreen(true)
    print(`parity: now fullscreen {display.fullscreen()}, resolution {r(display.resolution())}, vsync {display.vsync()}, cap {display.frame_rate_cap()}`)
    print(`parity: tiny window fails {fails(function() display.set_resolution(10, 10) end)}, negative cap fails {fails(function() display.set_frame_rate_cap(-1) end)}`)
    print(`parity: language {text.language()}, {text.language_count()} languages: {text.language_at(1)} {text.language_at(2)}, language 3 fails {fails(function() text.language_at(3) end)}`)
    print(`parity: start '{text.get("menu.start")}', has quit {text.has("menu.quit")}, missing '{text.get("menu.nope")}', has missing {text.has("menu.nope")}`)
    text.set_language("pt")
    print(`parity: in {text.language()}: start '{text.get("menu.start")}', quit '{text.get("menu.quit")}', English only '{text.get("menu.only_en")}'`)
    print(`parity: French fails {fails(function() text.set_language("fr") end)}, still {text.language()}, two lines {#text.get("help.lines")}`)
    game.quit()
end
