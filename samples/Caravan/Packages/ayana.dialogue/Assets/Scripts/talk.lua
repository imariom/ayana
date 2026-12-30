-- Shows the conversations of the player on the screen, letter by letter. It's on Prefabs/Talk.prefab, which is yours to change. It fills what's
-- there under it, by name: "Who", "Words", "Choice 1" to "Choice 6" with a "Choice 1 Label" in each, and "More", shown when there's more to say.
properties = {
    player = "Player", -- the tag or name of the object with the script dialogue
    letters = range(45, 0, 200, 1), -- in a second. 0: all at once
    next_action = "", -- an action that goes on, as a click does, such as "use"
}

local me, box, shown, whole, talker = nil, nil, 0, "", nil

local parts = {} -- everything under this, by name

local function gather(e)
    for _, c in e:children() do
        parts[c.name] = c
        gather(c)
    end
end

local function child(name) return parts[name] end

local function letters(s) return utf8.len(s) or #s end

local function first(s, n)
    if n >= letters(s) then return s end
    return s:sub(1, (utf8.offset(s, n + 1) or #s + 1) - 1)
end

local function refresh()
    local talk = talker:script("dialogue")
    local done = shown >= letters(whole)
    local list = talk.choices()
    for i = 1, 6 do
        local c = child("Choice " .. i)
        if c then
            c.active = done and list[i] ~= nil
            if c.active then child("Choice " .. i .. " Label").UiText.text = list[i] end
        end
    end
    local more = child("More")
    if more then more.active = done and #list == 0 end
end

local function show()
    local talk = talker:script("dialogue")
    box.active = talk.talking()
    if not box.active then return end
    local line = talk.line() or { who = "", text = "" }
    whole, shown = line.text, if properties.letters == 0 then math.huge else 0
    child("Who").UiText.text = line.who
    child("Words").UiText.text = first(whole, shown)
    refresh()
end

function on_enable(self)
    if me then return end
    me = self
    gather(self)
    box = parts.Box
    box.active = false
    events.on("dialogue", function(who)
        if who.tag == properties.player or who.name == properties.player then
            talker = who
            show()
        end
    end)
end

function on_update(self, dt)
    if not box.active then return end
    local all = letters(whole)
    if shown < all then
        shown = if properties.letters == 0 then math.huge else shown + dt * properties.letters
        child("Words").UiText.text = first(whole, math.floor(shown))
        if shown >= all then refresh() end
    end
    if properties.next_action ~= "" and input.action_pressed(properties.next_action) then go_on(self) end
end

-- The box's On Click: the whole line at once, then the next one.
function go_on(self)
    if not talker or not box.active then return end
    if shown < letters(whole) then
        shown = math.huge
        child("Words").UiText.text = whole
        refresh()
    else
        talker:script("dialogue").go_on()
    end
end

-- The choices' On Click.
function choose(self, sender)
    talker:script("dialogue").choose(tonumber(sender.name:match("%d+$")))
end
