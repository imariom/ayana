-- The menu, and what's on the screen while playing. Each computer has its own.
local COLORS = { vec(1, 0.62, 0.2), vec(0.25, 0.75, 1), vec(0.45, 1, 0.4), vec(1, 0.35, 0.65) }
local playing, view, rules, told, shown = false, nil, nil, "", 0

local function play(on)
    playing = on
    ui.show("Menu", not on)
    ui.show("Play", on)
    ui.hide("Pause")
    ui.hide("End")
    input.set_cursor_locked(on)
end

local function say(text)
    ui.set_text("Say", text)
    shown = 4
end

local function named()
    local name = scene.find("Name Field").UiTextInput.text
    save.set("name", name)
    return if name == "" then "Explorer" else name
end

function on_start(self)
    view, rules = scene.find("Main Camera"), scene.find("Game")
    scene.find("Name Field").UiTextInput.text = save.get("name", "")
    scene.find("Address Field").UiTextInput.text = save.get("address", "")
    play(net.online())
    ui.set_text("Status", net.problem()) -- why the last game ended
    events.on("net_ready", function()
        play(true)
        if net.is_host() and net.player() == 1 then
            local port = net.port()
            told = "Others join at " .. net.address() .. (if port == 7777 then "" else ":" .. port)
            say(told)
        end
    end)
    events.on("net_ended", function() scene.load("Scenes/Main.scene") end)
    events.on("net_player_joined", function(player) say(net.player_name(player) .. " is here") end)
    events.on("net_player_left", function(player) say(net.player_name(player) .. " left") end)
    events.on("net:took", function() audio.play("Sounds/take.wav", 0.5) end)
    events.on("net:brought", function(it)
        audio.play("Sounds/bring.wav", 0.7)
        say(net.player_name(net.owner(it)) .. " brought a cell")
    end)
    events.on("net:over", function(won) audio.play(if won then "Sounds/won.wav" else "Sounds/lost.wav", 0.7) end)
end

-- The buttons.
function host(self)
    if not net.host(4, 7777, "", named()) then ui.set_text("Status", net.problem()) end
end

function join(self)
    local address = scene.find("Address Field").UiTextInput.text
    save.set("address", address)
    ui.set_text("Status", "Looking for the game...")
    if not net.join(address, "", named()) then ui.set_text("Status", net.problem()) end
end

function alone(self)
    play(true)
    events.emit("alone")
end

function resume(self)
    ui.hide("Pause")
    input.set_cursor_locked(true)
end

function again(self)
    ui.hide("End")
    input.set_cursor_locked(true)
    events.emit("again")
end

function leave(self)
    net.leave()
    scene.load("Scenes/Main.scene")
end

-- Where something is, on the bar at the top: in the middle is straight ahead.
local function mark(name, at)
    local e = ui.find(name)
    if not at then ui.hide(name) return end
    ui.show(name)
    local to, ahead = at - view.position, view.forward
    local turn = math.deg(math.atan2(ahead.x * to.z - ahead.z * to.x, ahead.x * to.x + ahead.z * to.z))
    e.UiRect.position = vec(math.clamp(turn * 3.2, -290, 290), 0, 0)
end

function on_update(self, dt)
    if not playing then return end
    shown = math.max(0, shown - dt)
    if shown == 0 then ui.set_text("Say", "") end
    if input.pressed("escape") or input.pad_pressed("start") then
        ui.show("Pause")
        ui.set_text("Pause Text", told)
        input.set_cursor_locked(false)
    end
    local left, phase = math.max(0, math.ceil(net.get(rules, "left", 0))), net.get(rules, "phase", "")
    ui.set_text("Cells", net.get(rules, "done", 0) .. " of " .. net.get(rules, "needed", 0) .. " cells")
    ui.set_text("Clock", string.format("%d:%02d until the storm arrives", left // 60, left % 60))
    local ended = phase == "won" or phase == "lost"
    if ended ~= scene.find("End Shown").active then
        scene.find("End Shown").active = ended
        ui.show("End", ended)
        input.set_cursor_locked(not ended)
        ui.set_text("End Title", if phase == "won" then "The relay is on" else "The storm was faster")
        ui.set_text("End Text", if net.is_host() then "" else "Whoever hosts can start again")
        ui.show("Again", net.is_host())
    end

    -- Everyone, in their color, and the marks on the bar.
    local me, row = nil, 0
    for _, it in scene.find_all("Explorer") do
        row += 1
        local color = COLORS[(net.get(it, "slot", 1) - 1) % #COLORS + 1]
        local label, about = ui.find("Player " .. row), ""
        if net.get(it, "down", false) then about = "  (needs help)" elseif net.get(it, "carrying", false) then about = "  (carrying)" end
        ui.set_text("Player " .. row, (if net.online() then net.player_name(net.owner(it)) else "You") .. about)
        label.UiText.color = { x = color.x, y = color.y, z = color.z, w = 1 }
        ui.find("Mark " .. row).UiImage.color = { x = color.x, y = color.y, z = color.z, w = 1 }
        if net.mine(it) then me = it end
        mark("Mark " .. row, if net.mine(it) then nil else it.position)
    end
    for i = row + 1, 4 do
        ui.set_text("Player " .. i, "")
        ui.hide("Mark " .. i)
    end
    mark("Relay Mark", vec(0, 0, 0))
    local near, best = nil, 1e9
    for _, cell in scene.find_all("Cell") do
        local far = vector.magnitude(cell.position - view.position)
        if far < best then near, best = cell.position, far end
    end
    mark("Cell Mark", near)
    if not me then return end
    ui.set_value("Air", net.get(me, "air", 100) / 100)
    local hint, home = "", math.sqrt(me.position.x ^ 2 + me.position.z ^ 2) < 7
    if net.get(me, "down", false) then hint = "Out of air. A friend beside you helps you up"
    elseif net.get(me, "carrying", false) then hint = if home then "E: give it to the relay" else "Carry it to the relay. With a friend beside you it's faster"
    elseif near and vector.magnitude(near - me.position) < 2.6 then hint = "E: take the cell"
    elseif net.get(me, "air", 100) < 30 then hint = "Your air is low: go to a tent or to the relay" end
    ui.set_text("Hint", hint)
end
