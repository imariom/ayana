-- Audio parity (tests/gameplay/audio): the same as Driver.cs and Driver.cpp. Main sets the volumes and starts the
-- music, then loads Level2, which finds the music still playing and crossfades to its own.
local function r(x: number): number return math.floor(x * 100 + 0.5) end
local function fails(fn): boolean return not pcall(fn) end

local level2 = false

function on_start(self)
    level2 = scene.current() == "Scenes/Level2.scene"
    if level2 then
        print(`parity: Level2 hears '{music.current()}', playing {music.playing()}, music volume x100 {r(audio.volume("music"))}, own x100 {r(music.volume())}`)
        music.play("Audio/boss.ogg", 0.5)
        print(`parity: crossfading to '{music.current()}'`)
        return
    end
    print(`parity: volumes x100 {r(audio.volume("master"))} {r(audio.volume("music"))} {r(audio.volume("effects"))} {r(audio.volume("voice"))}`)
    audio.set_volume("music", 0.5)
    audio.set_volume("effects", 2)
    audio.set_volume("voice", -1)
    print(`parity: set x100 music {r(audio.volume("music"))}, effects {r(audio.volume("effects"))}, voice {r(audio.volume("voice"))}`)
    print(`parity: bad group fails {fails(function() audio.set_volume("sfx", 1) end)}, play in master fails {fails(function() audio.play_in("master", "Audio/x.wav") end)}`)
    print(`parity: music '{music.current()}', playing {music.playing()}`)
    music.play("Audio/theme.ogg", 1)
    music.play("Audio/theme.ogg", 1)
    music.set_volume(0.8)
    print(`parity: music '{music.current()}', playing {music.playing()}, own x100 {r(music.volume())}, empty track fails {fails(function() music.play("") end)}`)
    local speaker = scene.find("Speaker")
    speaker.AudioSource.volume = 0.25
    print(`parity: speaker in voice {speaker.AudioSource.group == "Voice"}, volume x100 {r(speaker.AudioSource.volume)}, playing {speaker:sound_playing()}`)
    local source = speaker.AudioSource
    print(`parity: heard everywhere {source.space == "Everywhere"}, distances x100 {r(source.nearDistance)} {r(source.farDistance)}`)
    source.space = "Position2D"
    source.farDistance = 8
    source.falloff = "Linear"
    print(`parity: placed in 2D {source.space == "Position2D"}, far x100 {r(source.farDistance)}, linear {source.falloff == "Linear"}`)
    audio.set_volume("voice", 1)
end

function on_update(self, dt)
    local f = game.frame()
    if not level2 then
        if f == 5 then scene.load("Scenes/Level2.scene") end
        return
    end
    if f == 40 then
        print(`parity: frame 40 '{music.current()}'`)
        music.stop(1)
        print(`parity: stopped: '{music.current()}', playing {music.playing()}`)
    end
    if f == 45 then game.quit() end
end
