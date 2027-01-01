#!/usr/bin/env python3
"""Writes the Market Day sample (TODO 6.8 and 6.11, D-382, D-386): a square full of people who each go their own way from stall to stall, a shopping list, and a
settings menu that lets more people play it.

    python tools/samples/gen_marketday.py [AYANA_TESTS]

The engine's own code makes the square's Navigation Mesh: the program ayana_tests, build/macos-debug's unless another is named. "-" leaves it as it is.
Writes samples/MarketDay/, and copies the explorer from samples/LostGate. Run it again after changing something here; the output is the same every time.
"""

import io
import json
import math
import os
import random
import struct
import subprocess
import sys
import wave

from kit import ROOT, Sample, num, png, rect, turn, vec, words

s = Sample("MarketDay")
UP, SIDE, AHEAD = (0, 1, 0), (0, 0, 1), (1, 0, 0)
RATE = 22050
HALF = 19  # the square: from -19 to 19
# Coats and scarves, linear red, green and blue. The first is the explorer's own.
COATS = (None, ((0.3, 0.05, 0.035), (0.75, 0.62, 0.4)), ((0.42, 0.24, 0.05), (0.08, 0.2, 0.3)), ((0.07, 0.2, 0.08), (0.75, 0.5, 0.08)), ((0.24, 0.07, 0.26), (0.5, 0.5, 0.55)), ((0.36, 0.33, 0.28), (0.45, 0.06, 0.05)))

# What the stalls sell: a name, the shape of one, its size and color, the awning's color. The first five are on the list.
STALLS = [
    ("Green apples", "Sphere", (0.2, 0.19, 0.2), (0.42, 0.66, 0.12), (0.2, 0.5, 0.26)),
    ("Bread", "Capsule", (0.2, 0.26, 0.2), (0.74, 0.44, 0.17), (0.86, 0.6, 0.2)),
    ("Flowers", "Cone", (0.2, 0.34, 0.2), (0.92, 0.32, 0.62), (0.76, 0.3, 0.6)),
    ("Fish", "Fish", (0.17, 0.13, 0.4), (0.5, 0.62, 0.72), (0.14, 0.36, 0.7)),
    ("Cheese", "Cylinder", (0.32, 0.14, 0.32), (0.96, 0.78, 0.28), (0.95, 0.82, 0.3)),
    ("Red apples", "Sphere", (0.2, 0.19, 0.2), (0.74, 0.12, 0.08), (0.72, 0.16, 0.12)),
    ("Pumpkins", "Sphere", (0.38, 0.3, 0.38), (0.93, 0.45, 0.08), (0.9, 0.42, 0.1)),
    ("Pots", "Cylinder", (0.24, 0.3, 0.24), (0.66, 0.34, 0.22), (0.5, 0.3, 0.22)),
    ("Lemons", "Sphere", (0.17, 0.17, 0.22), (0.98, 0.86, 0.16), (0.2, 0.6, 0.62)),
    ("Cloth", "Cube", (0.34, 0.12, 0.5), (0.36, 0.3, 0.75), (0.4, 0.32, 0.7)),
]
PLACES = [(8.5 if i % 2 else -8.5, -11.5 + (i // 2) * 5.6) for i in (3, 0, 7, 9, 4, 5, 1, 2, 6, 8)]  # the middle of each one's counter; it looks at the fountain

# Every text that's shown, by its key: in English, Arabic and Hindi (D-441). %s is a stall's name.
TEXTS = {
    "list.title": ("Shopping list", "قائمة التسوق", "खरीदारी की सूची"),
    "list.done": ("ALL DONE", "اكتملت", "सब हो गया"),
    "hint": ("WASD: walk     E: buy     Tab: settings", "WASD: المشي     E: الشراء     Tab: الإعدادات", "WASD: चलें     E: खरीदें     Tab: सेटिंग्स"),
    "say.done": ("That's all of it. A good market day!", "هذا كل شيء. يوم جميل في السوق!", "बस, सब मिल गया। बाज़ार का अच्छा दिन!"),
    "say.bought": ("%s: in the basket", "%s: في السلة", "%s: टोकरी में"),
    "say.not_listed": ("%s: not on the list", "%s: ليس في القائمة", "%s: सूची में नहीं"),
    "say.already": ("%s: already in the basket", "%s: موجود في السلة", "%s: पहले से टोकरी में"),
    "say.buy": ("%s: press E to buy", "%s: اضغط E للشراء", "%s: खरीदने के लिए E दबाएँ"),
    "sound.coins": ("[coins clink]", "[رنين نقود]", "[सिक्के खनकते हैं]"),
    "sound.bell": ("[the tower's bell strikes]", "[يدق جرس البرج]", "[मीनार की घंटी बजती है]"),
    "sound.water": ("[a fountain splashes]", "[خرير النافورة]", "[फव्वारे का पानी छलकता है]"),
    "sound.crowd": ("[many people talk]", "[أصوات أناس كثيرين]", "[बहुत से लोग बातें करते हैं]"),
    "settings.open": ("Settings", "الإعدادات", "सेटिंग्स"),
    "settings.title": ("Settings for everyone", "إعدادات للجميع", "सबके लिए सेटिंग्स"),
    "settings.text": ("Text size", "حجم النص", "अक्षरों का आकार"),
    "settings.interface": ("Interface size", "حجم الواجهة", "इंटरफ़ेस का आकार"),
    "settings.captions": ("Captions for sounds", "تعليقات للأصوات", "आवाज़ों के कैप्शन"),
    "settings.motion": ("Less motion", "حركة أقل", "कम हलचल"),
    "settings.colors1": ("Colors: as designed", "الألوان: كما صُمّمت", "रंग: जैसे बनाए गए"),
    "settings.colors2": ("Colors: help with red", "الألوان: مساعدة مع الأحمر", "रंग: लाल में मदद"),
    "settings.colors3": ("Colors: help with green", "الألوان: مساعدة مع الأخضر", "रंग: हरे में मदद"),
    "settings.colors4": ("Colors: help with blue", "الألوان: مساعدة مع الأزرق", "रंग: नीले में मदद"),
    "settings.language": ("Language: English", "اللغة: العربية", "भाषा: हिन्दी"),
    "settings.close": ("Back to the market", "العودة إلى السوق", "बाज़ार में वापस"),
    "guide": ("Guide", "المرشد", "गाइड"),
    "guide.captions": ("Captions look like this", "هكذا تبدو التعليقات", "कैप्शन ऐसे दिखते हैं"),
    "stall.green_apples": ("Green apples", "تفاح أخضر", "हरे सेब"),
    "stall.bread": ("Bread", "خبز", "रोटी"),
    "stall.flowers": ("Flowers", "زهور", "फूल"),
    "stall.fish": ("Fish", "سمك", "मछली"),
    "stall.cheese": ("Cheese", "جبن", "पनीर"),
    "stall.red_apples": ("Red apples", "تفاح أحمر", "लाल सेब"),
    "stall.pumpkins": ("Pumpkins", "قرع", "कद्दू"),
    "stall.pots": ("Pots", "أوانٍ", "बर्तन"),
    "stall.lemons": ("Lemons", "ليمون", "नींबू"),
    "stall.cloth": ("Cloth", "أقمشة", "कपड़ा"),
    "call.green_apples": ("Green apples, crisp and sour!", "تفاح أخضر، مقرمش وحامض!", "हरे सेब, करारे और खट्टे!"),
    "call.bread": ("Bread, still warm!", "خبز، ما زال ساخنًا!", "रोटी, अभी भी गरम!"),
    "call.flowers": ("Flowers for your table!", "زهور لمائدتك!", "आपकी मेज़ के लिए फूल!"),
    "call.fish": ("Fish, caught this morning!", "سمك، صيد هذا الصباح!", "मछली, आज सुबह की पकड़ी!"),
    "call.cheese": ("Cheese from the hills!", "جبن من التلال!", "पहाड़ों का पनीर!"),
    "call.red_apples": ("Red apples, sweet as honey!", "تفاح أحمر، حلو كالعسل!", "लाल सेब, शहद जैसे मीठे!"),
    "call.pumpkins": ("Pumpkins, big ones!", "قرع كبير!", "कद्दू, बड़े-बड़े!"),
    "call.pots": ("Pots that don't leak!", "أوانٍ لا تسرّب!", "बर्तन जो टपकते नहीं!"),
    "call.lemons": ("Lemons, full of sun!", "ليمون مليء بالشمس!", "नींबू, धूप से भरे!"),
    "call.cloth": ("Cloth in every color!", "أقمشة بكل الألوان!", "हर रंग का कपड़ा!"),
}

CROWD = """-- Makes the crowd, and sends each of them from stall to stall (Market Day, D-386). Everyone is an object of their own.
properties = { count = 240, half = 17 }

local all, map, turn, stalls, kinds, ready = {}, nil, 0, nil, {}, 0

-- Somewhere in the square, but not in the fountain or a stall.
local function anywhere()
    for try = 1, 20 do
        local to = vec((math.random() * 2 - 1) * properties.half, 0, (math.random() * 2 - 1) * properties.half)
        local free = vector.magnitude(to) > 3.6
        for _, stall in stalls do free = free and vector.magnitude(stall.position - to) > 2.6 end
        if free then return to end
    end
    return vec(0, 0, 6)
end

-- A place at the counter of a stall, or somewhere in the square.
local function somewhere()
    if math.random() < 0.25 then return anywhere(), nil end
    local stall = stalls[math.random(#stalls)]
    local out = stall.position.x > 0 and -1 or 1
    return stall.position + vec(out * (1.5 + math.random() * 1.1), 0, (math.random() * 2 - 1) * 1.7), stall
end

local function send(one)
    local to, stall = somewhere()
    if one.who:walk_to(map, to, one.speed) then
        one.stall, one.goes = stall, true
        one.who:play_clip("Walk")
        one.who.Animator3D.speed = one.speed / 1.2 -- the steps of the clip are made for 1.2
    end
end

function on_start(self)
    map, stalls = scene.find("Navigation"), scene.find_all("Stall")
    game.state.visits = 0
    kinds = scene.find_all("Kind")
    screen.fade(1, 0)
end

-- A few more people. All of them at once would take too long for one frame on a slow computer.
local function add_some(most)
    if ready < #kinds then -- first their models, as the first clip of each is read from its file
        ready += 1
        kinds[ready]:play_clip("Walk")
        return
    end
    for _ = 1, math.min(most, properties.count - #all) do
        local who = scene.spawn(kinds[#all % #kinds + 1], anywhere())
        if not who then break end
        table.insert(all, { who = who, speed = 0.95 + math.random() * 0.6, wait = 0 })
        send(all[#all])
    end
    if #all < properties.count then return end
    for _, kind in kinds do kind:destroy() end
    kinds = {}
    game.state.people = #all
    screen.fade(0, 0.8)
end

function on_update(self, dt)
    if #kinds > 0 then return add_some(12) end
    local now = game.time()
    for i = 1, math.min(20, #all) do -- the next 20 of them: each is asked about five times a second
        turn = turn % #all + 1
        local one = all[turn]
        if one.goes and not one.who:walking() then
            one.goes, one.wait = false, now + (one.stall and 3 + math.random() * 6 or 0.5)
            one.who:play_clip("Idle")
            one.who.Animator3D.speed = 1
            if one.stall then
                local at, stall = one.who.position, one.stall.position
                one.who:look_at(at - vec(stall.x - at.x, 0, 0)) -- to the counter; the model looks along +Z
                game.state.visits += 1
            end
        elseif not one.goes and now > one.wait then
            send(one)
        end
    end
end
"""

SHOPPER = """-- The shopper: WASD or the arrows. It walks on the Navigation Mesh as the crowd does, so that they walk around each other.
properties = { speed = 2.8 }

local LIST = { "Green apples", "Bread", "Flowers", "Fish", "Cheese" }
local PICTURES = { ["Green apples"] = "🍏", Bread = "🍞", Flowers = "💐", Fish = "🐟", Cheese = "🧀" } -- from the emoji font in Fonts (D-442)
local map, stalls, bought, near, language = nil, nil, {}, nil, ""

-- A stall's text in the player's language: "stall.red_apples" is its name, "call.red_apples" what its keeper calls.
local function key(kind, thing) return kind .. "." .. string.gsub(string.lower(thing), " ", "_") end

local function say(what: string?, thing: string?) ui.set_text("Say", what and string.format(text.get("say." .. what), thing and text.get(key("stall", thing))) or "") end

local function show_list()
    local lines = {}
    for _, thing in LIST do table.insert(lines, (bought[thing] and "✓  " or "○  ") .. PICTURES[thing] .. "  " .. text.get(key("stall", thing))) end
    ui.set_text("List", table.concat(lines, "\\n"))
end

function on_start(self)
    map, stalls = scene.find("Navigation"), scene.find_all("Stall")
    game.state.bought = 0
    ui.show("Stamp", false)
    show_list()
end

local function buy(self, thing)
    bought[thing] = true
    game.state.bought += 1
    show_list()
    self:play_sound()
    captions.show("sound.coins")
    if game.state.bought == #LIST then
        say("done")
        ui.show("Stamp")
        print("The list is done")
    else
        say("bought", thing)
    end
end

local function look_around(self)
    local closest, far = nil, 3.5
    for _, stall in stalls do
        local d = vector.magnitude(stall.position - self.position)
        if d < far then closest, far = stall, d end
    end
    if closest == near then return end
    near = closest
    if not near then
        say(nil)
        return
    end
    captions.show(key("call", near.name), 0, key("stall", near.name))
    if not table.find(LIST, near.name) then say("not_listed", near.name)
    elseif bought[near.name] then say("already", near.name)
    else say("buy", near.name) end
end

function on_update(self, dt)
    if language ~= text.language() then -- picked in the settings
        language, near = text.language(), nil
        show_list()
    end
    local x, y = input.axis("horizontal"), input.axis("vertical")
    local moving = math.abs(x) + math.abs(y) > 0.15 and not game.state.menu
    if moving then
        local way = vector.normalize(vec(x, 0, -y))
        for _, far in { 1.4, 0.7, 0.35 } do
            if self:walk_to(map, self.position + way * far, properties.speed) then break end
        end
    elseif self:walking() then
        self:walk_to(map, self.position, properties.speed)
    end
    local clip = moving and "Walk" or "Idle"
    if self.Animator3D.clip ~= clip then
        self:play_clip(clip)
        self.Animator3D.speed = moving and 2 or 1
    end
    look_around(self)
    if near and input.pressed("e") and not game.state.menu and table.find(LIST, near.name) and not bought[near.name] then buy(self, near.name) end
end
"""

FOLLOW = """-- The camera, above and behind the shopper.
function on_late_update(self, dt)
    local at = scene.find("Shopper").position
    self.position = self.position + (at + vec(0, 4.9, 7.6) - self.position) * math.min(1, dt * 4)
    self:look_at(self.position + vec(0, -3.1, -8.2))
end
"""

BELL = """-- The bell of the tower strikes now and then, and the ground shakes a little. With less motion it doesn't: camera.shake asks for that by itself.
properties = { first = 6, every = 40 }

local next_time

function on_start(self)
    next_time = properties.first
    game.state.strikes = 0
end

function on_update(self, dt)
    if game.time() < next_time then return end
    next_time += properties.every
    game.state.strikes += 1
    self:play_sound() -- its caption is on the Audio Source
    camera.shake(0.12, 1.2)
end
"""

SETTINGS = """-- The settings menu (Market Day, D-382). The engine does what each setting says; the game offers them, and keeps them in its save.
local filters = { "none", "protanopia", "deuteranopia", "tritanopia" }
local filter = 1

local function apply()
    accessibility.set_text_scale(ui.value("Text Size"))
    accessibility.set_ui_scale(ui.value("Interface Size"))
    accessibility.set_reduce_motion(ui.value("Less Motion") > 0)
    accessibility.set_color_filter(filters[filter])
    captions.set_enabled(ui.value("Captions") > 0)
    ui.set_text("Colors Label", text.get("settings.colors" .. filter))
end

function on_start(self)
    game.state.menu = false
    ui.set_value("Text Size", save.get("text_size", 1))
    ui.set_value("Interface Size", save.get("ui_size", 1))
    ui.set_value("Captions", save.get("captions", 1))
    ui.set_value("Less Motion", save.get("less_motion", 0))
    filter = save.get("filter", 1)
    text.set_language(save.get("language", text.language()))
    apply()
    ui.show("Settings", false)
end

function changed(self)
    save.set("text_size", ui.value("Text Size"))
    save.set("ui_size", ui.value("Interface Size"))
    save.set("captions", ui.value("Captions"))
    save.set("less_motion", ui.value("Less Motion"))
    save.set("filter", filter)
    apply()
    if captions.enabled() then captions.show("guide.captions", 0, "guide") end
end

function next_colors(self)
    filter = filter % #filters + 1
    changed(self)
end

-- UI Texts with a Key follow at once; what scripts wrote, they write again.
function next_language(self)
    local at = 1
    for i = 1, text.language_count() do
        if text.language_at(i) == text.language() then at = i end
    end
    text.set_language(text.language_at(at % text.language_count() + 1))
    save.set("language", text.language())
    changed(self)
end

function toggle(self)
    game.state.menu = not game.state.menu
    ui.show("Settings", game.state.menu)
end

function on_update(self, dt)
    if input.pressed("tab") or input.pressed("escape") and game.state.menu then toggle(self) end
end
"""


def thing(name, mesh, pos, scale, color, rough=0.85, *more, rot=(0, 0, 0, 1), parent="", solid=False, tag="") -> str:
    """`color`: red, green and blue, or the name of a material's file."""
    look = f"materialAsset {s.asset(f'Materials/{color}.material')}" if isinstance(color, str) else f"material {{ baseColor {vec(*color)} roughness {num(rough)} }}"
    return s.entity(name, f"  MeshRenderer {{ mesh {mesh} {look} }}", *(["  Collider3D { }"] if solid else []), *more, pos=pos, scale=scale, rot=rot, parent=parent, tag=tag)


def person(name, coat, *more, clip="Idle", **where) -> str:
    model = s.asset(f"Models/person{coat}.glb" if coat else "Models/explorer.glb")
    return s.entity(name, f"  MeshRenderer {{ model {model} material {{ baseColor (1 1 1) }} }}", f'  Animator3D {{ clip "{clip}" startAnywhere true }}', *more, **where)


def dressed(model: bytes, coat, scarf) -> bytes:
    """The explorer in other clothes: its colors are on its vertices, and the coat's are the blue ones."""
    out, size = bytearray(model), struct.unpack("<I", model[12:16])[0]
    about = json.loads(model[20:20 + size])
    colors = about["accessors"][about["meshes"][0]["primitives"][0]["attributes"]["COLOR_0"]]
    start = 20 + size + 8 + about["bufferViews"][colors["bufferView"]].get("byteOffset", 0) + colors.get("byteOffset", 0)
    for i in range(colors["count"]):
        red, green, blue = struct.unpack_from("<3H", model, start + i * 8)
        to, shade = (coat, blue / 11000) if blue > red * 1.4 and blue > green * 1.2 else (scarf, red / 40000) if red > 25000 and red > green * 4 else (None, 0)
        if to:
            struct.pack_into("<3H", out, start + i * 8, *(min(65535, round(c * shade * 65535)) for c in to))
    return bytes(out)


def stall(i, rng):
    """Along +Z it's open: there are its goods, and its keeper is behind them."""
    name, shape, size, color, cloth = STALLS[i]
    x, z = PLACES[i]
    wood = (0.42, 0.27, 0.16)
    yield s.entity(name, pos=(x, 0, z), rot=turn(UP, 90 if x < 0 else -90), tag="Stall")

    def part(what, mesh, pos, scale, look, *more, **where):
        return thing(f"{name} {what}", mesh, pos, scale, look, 0.85, *more, parent=name, **where)
    yield part("Counter", "Cube", (0, 0.42, 0), (3.2, 0.84, 1.1), wood, "  Collider3D { size (1.05 4 1.1) offset (0 1.5 0) }")
    yield part("Top", "Cube", (0, 0.87, 0.04), (3.4, 0.07, 1.3), (0.56, 0.38, 0.23))
    yield part("Apron", "Cube", (0, 0.5, 0.57), (3.2, 0.5, 0.03), cloth)
    for k, (px, pz) in enumerate(((-1.6, 0.6), (1.6, 0.6), (-1.6, -1.5), (1.6, -1.5))):
        yield part(f"Pole {k + 1}", "Cylinder", (px, 1.2 if pz > 0 else 1.35, pz), (0.07, 2.4 if pz > 0 else 2.7, 0.07), wood)
    for k in range(8):  # an awning in stripes
        yield part(f"Awning {k + 1}", "Cube", (-1.575 + k * 0.45, 2.62, -0.4), (0.45, 0.05, 2.7), cloth if k % 2 == 0 else (0.93, 0.9, 0.84), rot=turn(AHEAD, 9))
        yield part(f"Fringe {k + 1}", "Cube", (-1.575 + k * 0.45, 2.28, 0.94), (0.45, 0.26, 0.03), cloth if k % 2 == 0 else (0.93, 0.9, 0.84))
    across = max(3, int(2.9 / (max(size[0], 0.2) * 1.25)))
    for row in range(2):
        for k in range(across):
            shade = rng.uniform(0.85, 1.12)
            own = tuple(min(1, c * shade) for c in color)
            if name == "Cloth":
                own = ((0.7, 0.2, 0.25), (0.2, 0.4, 0.7), (0.85, 0.7, 0.3), (0.3, 0.55, 0.4), (0.5, 0.3, 0.6))[(k + row * 2) % 5]
            elif name == "Flowers":
                own = ((0.92, 0.32, 0.62), (0.98, 0.82, 0.25), (0.9, 0.9, 0.95), (0.6, 0.4, 0.85))[(k + row) % 4]
            at = ((k - (across - 1) / 2) * 2.95 / across, 0.905 + (0 if shape == "Cylinder" else 0) + size[1] / 2 + (0.09 if row == 0 else 0), -0.2 + row * 0.42)
            where = dict(rot=turn(AHEAD, 180)) if shape == "Cone" else dict(rot=turn(SIDE, 90)) if shape == "Capsule" else {}
            yield part(f"Ware {row + 1} {k + 1}", "Sphere" if shape == "Fish" else shape, at, size, own, **where)
            if shape == "Fish":
                yield part(f"Tail {row + 1} {k + 1}", "Cone", (at[0], at[1], at[2] - 0.22), (0.05, 0.14, 0.16), own, rot=turn(AHEAD, 90))
    yield part("Shelf", "Cube", (0, 0.94, -0.2), (3.1, 0.08, 0.4), wood)
    yield person(f"{name} Keeper", (i * 5 + 1) % 6, pos=(0.3 if i % 2 else -0.3, 0, -1), parent=name)


def house(name, x, z, wide, deep, high, color, face):
    """`face`: the degrees that its front is turned by, from +Z."""
    yield s.entity(name, pos=(x, 0, z), rot=turn(UP, face))

    def part(what, mesh, pos, scale, look, **where):
        return thing(f"{name} {what}", mesh, pos, scale, look, 0.9, parent=name, **where)
    yield part("Walls", "Cube", (0, high / 2, 0), (wide, high, deep), color, solid=True)
    side = wide / math.sqrt(2)
    yield part("Gable", "Cube", (0, high, 0), (side, side, deep - 0.04), color, rot=turn(SIDE, 45))
    for what, way in (("Left Roof", -1), ("Right Roof", 1)):
        yield part(what, "Cube", (way * (wide / 4 + 0.12), high + wide / 4 + 0.02, 0), (side + 0.5, 0.18, deep + 0.6), (0.5, 0.2, 0.14), rot=turn(SIDE, -45 * way))
    yield part("Base", "Cube", (0, 0.3, 0.03), (wide + 0.06, 0.6, deep + 0.06), (0.5, 0.47, 0.43))
    yield part("Door", "Cube", (-wide * 0.22, 1.05, deep / 2 + 0.02), (0.95, 2.1, 0.1), (0.3, 0.19, 0.12))
    floors = int((high - 0.6) // 2.3)
    for f in range(floors + 1):
        for k, wx in enumerate((-wide * 0.28, 0, wide * 0.28) if f else (wide * 0.05, wide * 0.3)):
            y = 1.5 + f * 2.3
            if y > high + wide * 0.5 - 1.6 or (y > high - 0.7 and k != 1):
                continue
            yield part(f"Window {f} {k}", "Cube", (wx, y, deep / 2 + 0.02), (0.72, 1.05, 0.08), (0.2, 0.28, 0.34))
            for dx in (-0.55, 0.55):
                yield part(f"Shutter {f} {k} {dx}", "Cube", (wx + dx, y, deep / 2 + 0.03), (0.32, 1.1, 0.08), (0.24, 0.42, 0.38))
            yield part(f"Sill {f} {k}", "Cube", (wx, y - 0.6, deep / 2 + 0.1), (0.95, 0.09, 0.26), (0.62, 0.58, 0.52))


def town(rng):
    colors = [(0.93, 0.78, 0.56), (0.86, 0.58, 0.44), (0.72, 0.78, 0.74), (0.94, 0.86, 0.72), (0.8, 0.52, 0.5), (0.9, 0.72, 0.42), (0.68, 0.72, 0.8)]
    edge, k = HALF + 3, 0
    for face, line in ((0, lambda t: (t, -edge)), (90, lambda t: (-edge, t)), (-90, lambda t: (edge, t))):  # the near side is open, for the camera
        at = -HALF - 1.0
        while at < HALF + 1:
            wide = rng.uniform(5.2, 7)
            if at + wide > HALF + 1.4:
                wide = max(3.8, HALF + 1.2 - at)
            x, z = line(at + wide / 2)
            tower = face == 0 and abs(at + wide / 2) < wide / 2
            if not tower:
                yield from house(f"House {k + 1}", x, z, wide - 0.1, 6, rng.uniform(4.6, 7.4), colors[k % 7], face)
            else:
                stone = (0.74, 0.69, 0.6)
                yield thing("Tower", "Cube", (x, 7, z), (wide - 0.4, 14, 5.6), stone, solid=True)
                yield thing("Tower Belt", "Cube", (x, 9.4, z), (wide, 0.35, 6), (0.6, 0.55, 0.47))
                yield thing("Tower Top", "Cone", (x, 16.4, z), (wide * 1.25, 4.8, wide * 1.25), (0.3, 0.42, 0.42))
                yield thing("Tower Door", "Cube", (x, 1.6, z + 2.82), (1.9, 3.2, 0.12), (0.3, 0.19, 0.12))
                yield thing("Clock", "Cylinder", (x, 7.6, z + 2.84), (2.5, 0.12, 2.5), (0.95, 0.93, 0.86), rot=turn(AHEAD, 90))
                yield thing("Clock Hour", "Cube", (x - 0.25, 7.85, z + 2.92), (0.12, 0.72, 0.05), (0.12, 0.1, 0.1), rot=turn(SIDE, 45))
                yield thing("Clock Minute", "Cube", (x, 8.05, z + 2.92), (0.09, 1, 0.05), (0.12, 0.1, 0.1))
                yield thing("Belfry", "Cube", (x, 11.4, z + 2.72), (1.7, 2.4, 0.3), (0.1, 0.1, 0.12))
                yield thing("Bell", "Cone", (x, 11.5, z + 2.95), (1.1, 1.3, 1.1), (0.82, 0.6, 0.26), 0.3,
                            f'  AudioSource {{ clip {s.asset("Sounds/bell.wav")} caption "sound.bell" volume 0.8 playOnStart false }}', s.script("bell"))
            k += 1
            at += wide


def fountain():
    for i, x in enumerate((-15.2, 15.2)):  # a low wall on the near side, with a gap
        yield thing(f"Wall {i + 1}", "Cube", (x, 0.45, HALF + 0.6), (HALF * 2 - 27, 0.9, 0.6), (0.66, 0.6, 0.52), solid=True)
    yield thing("Chain", "Cube", (0, 0.6, HALF + 0.6), (20, 0.08, 0.08), (0.2, 0.2, 0.22), solid=True)
    stone = (0.7, 0.67, 0.6)
    yield thing("Basin", "Cylinder", (0, 0.3, 0), (5.4, 0.6, 5.4), stone, 0.7, "  Collider3D { size (0.94 8 0.94) offset (0 4 0) }")  # high, so that its rim is no place to walk
    yield thing("Basin Water", "Cylinder", (0, 0.602, 0), (4.8, 0.02, 4.8), (0.12, 0.38, 0.46), 0.05)
    yield thing("Pillar", "Cylinder", (0, 1.1, 0), (0.6, 1.6, 0.6), stone, 0.7)
    yield thing("Bowl", "Cylinder", (0, 1.9, 0), (2.2, 0.2, 2.2), stone, 0.7)
    yield thing("Bowl Water", "Cylinder", (0, 2.005, 0), (1.9, 0.02, 1.9), (0.16, 0.46, 0.54), 0.05)
    yield thing("Tip", "Sphere", (0, 2.3, 0), (0.6, 0.6, 0.6), stone, 0.7)
    yield s.entity("Water Sound", f'  AudioSource {{ clip {s.asset("Sounds/water.wav")} caption "sound.water" volume 0.7 loop true space Position3D nearDistance 3 farDistance 22 }}', pos=(0, 1.5, 0))
    for i, (x, z) in enumerate(((-15.5, -14.5), (15.5, -14.5), (-15.5, 15), (15.5, 15), (-4.2, -15.5), (4.2, -15.5))):  # trees in tubs
        yield thing(f"Tub {i + 1}", "Cylinder", (x, 0.35, z), (1.3, 0.7, 1.3), (0.5, 0.32, 0.2), solid=True)
        yield thing(f"Trunk {i + 1}", "Cylinder", (x, 1.4, z), (0.2, 1.6, 0.2), (0.36, 0.25, 0.17))
        for k, (dx, y, dz, r) in enumerate(((0, 2.9, 0, 1.9), (0.5, 2.5, 0.3, 1.2), (-0.5, 2.55, -0.2, 1.3))):
            yield thing(f"Leaves {i + 1} {k + 1}", "Sphere", (x + dx, y, z + dz), (r, r * 0.9, r), (0.25 + k * 0.03, 0.44 + k * 0.03, 0.17))
    for line, z in enumerate((-8.7, 2.5, 13.6)):  # flags over the square
        for k in range(23):
            t = (k + 0.5) / 23
            yield thing(f"Flag {line + 1} {k + 1}", "Cone", (-HALF + t * HALF * 2, 6.3 - 2.2 * (1 - (2 * t - 1) ** 2), z), (0.42, 0.5, 0.03), ((0.86, 0.24, 0.2), (0.95, 0.8, 0.3), (0.2, 0.45, 0.7), (0.92, 0.9, 0.84))[k % 4], rot=turn(AHEAD, 180))


# --- The menu ---

INK, LIGHT, GOLD = (0.09, 0.11, 0.17, 0.95), (0.2, 0.24, 0.34, 1), (0.98, 0.78, 0.3, 1)


def image(color) -> str:
    return f"  UiImage {{ color {vec(*color)} }}"


def label(key, size, align="Left", up="Middle", color=(1, 1, 1, 0.95)) -> str:
    """A text by its key; "" is one that a script writes."""
    text = words(TEXTS[key][0] if key else "", size, align, color).replace("verticalAlign Middle", f"verticalAlign {up}")
    return text.replace("UiText {", f'UiText {{ key "{key}"', 1) if key and key != "settings.colors1" else text


def menu():
    left, whole = (0, 0), "  UiRect { anchorMin (0 0) anchorMax (1 1) pivot (0.5 0.5) position (0 0) size (0 0) }"

    def call(when, function):
        return f'{when} {{ target {s.guid("Menu")} method "{function}" }}'

    def slider(name, text, y, low, high):
        yield s.entity(f"{name} Label", rect((36, y), (300, 44), left, (0, 0.5)), label(text, 20), parent="Settings")
        yield s.entity(name, rect((350, y), (254, 16), left, (0, 0.5)), image(LIGHT), "  UiButton { }",
                       f"  UiSlider {{ value 1 min {num(low)} max {num(high)} step 0.1 fill {s.guid(name + ' Fill')} handle {s.guid(name + ' Handle')} {call('onValueChanged', 'changed')} }}", parent="Settings")
        yield s.entity(f"{name} Fill", whole, image(GOLD), parent=name)
        yield s.entity(f"{name} Handle", rect((0, 0), (18, 34), (0, 0.5)), image((1, 1, 1, 1)), parent=name)

    def switch(name, text, y):
        yield s.entity(name, rect((36, y), (568, 44), left, (0, 0.5)), image((1, 1, 1, 0)), "  UiButton { }", f"  UiToggle {{ isOn false checkmark {s.guid(name + ' Check')} {call('onValueChanged', 'changed')} }}", parent="Settings")
        yield s.entity(f"{name} Box", rect((314, 0), (32, 32), (0, 0.5), (0, 0.5)), image(LIGHT), parent=name)
        yield s.entity(f"{name} Check", rect((0, 0), (20, 20)), image(GOLD), parent=f"{name} Box")
        yield s.entity(f"{name} Label", rect((0, 0), (300, 44), (0, 0.5), (0, 0.5)), label(text, 20), parent=name)

    def button(name, text, where, parent, function):
        yield s.entity(name, where, image(LIGHT), f"  UiButton {{ hoverColor (1.4 1.4 1.4 1) focusedColor (1.4 1.4 1.4 1) {call('onClick', function)} }}", parent=parent)
        yield s.entity(f"{name} Label" if name != "Next Colors" else "Colors Label", whole, label(text, 20, "Center"), parent=name)
    yield s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }")
    # The list hangs a little crooked, and is stamped when it's done (D-440).
    tilted = lambda where, angle: where.replace(" position", f" rotation {num(angle)} position")
    yield s.entity("List Back", tilted(rect((30, 36), (300, 250), left, left), 2.5), image((0.09, 0.11, 0.17, 0.72)), parent="Interface")
    yield s.entity("List Title", rect((18, 12), (264, 40), left, left), label("list.title", 22, color=GOLD), parent="List Back")
    yield s.entity("List", rect((18, 58), (270, 182), left, left), label("", 18, up="Top"), parent="List Back")
    yield s.entity("Stamp", tilted(rect((-42, -14), (150, 50), (1, 1)), 14), image(GOLD), "  UiTween { tracks [ { property Scale from (2.2 2.2) to (1 1) duration 0.35 ease Out } { property Rotate fromAngle 40 toAngle 0 duration 0.35 ease Out } { property Fade fromAlpha 0 toAlpha 1 duration 0.2 } ] }", parent="List Back")
    yield s.entity("Stamp Label", whole, label("list.done", 20, "Center", color=(0.09, 0.11, 0.17, 1)).replace("shadowColor (0 0 0 0.6)", "shadowColor (0 0 0 0)"), parent="Stamp")
    yield s.entity("Say", rect((0, 80), (640, 60), (0.5, 0), (0.5, 0.5)), label("", 24, "Center"), parent="Interface")
    yield s.entity("Hint", rect((-20, -16), (420, 34), (1, 1), (1, 1)), label("hint", 16, "Right"), parent="Interface")
    yield from button("Open Settings", "settings.open", rect((-20, 20), (150, 48), (1, 0), (1, 0)), "Interface", "toggle")
    yield s.entity("Menu", s.script("settings"), parent="Interface")
    yield s.entity("Settings", rect((0, 0), (640, 556)), image(INK), parent="Interface")
    yield s.entity("Settings Title", rect((36, 46), (400, 56), left, (0, 0.5)), label("settings.title", 26, color=GOLD), parent="Settings")
    yield from slider("Text Size", "settings.text", 116, 1, 2)
    yield from slider("Interface Size", "settings.interface", 176, 0.8, 1.3)
    yield from switch("Captions", "settings.captions", 236)
    yield from switch("Less Motion", "settings.motion", 296)
    yield from button("Next Colors", "settings.colors1", rect((36, 362), (568, 54), left, (0, 0.5)), "Settings", "next_colors")
    yield from button("Next Language", "settings.language", rect((36, 432), (568, 54), left, (0, 0.5)), "Settings", "next_language")
    yield from button("Close Settings", "settings.close", rect((36, 502), (568, 54), left, (0, 0.5)), "Settings", "toggle")


# --- Sounds ---

def wav(samples) -> bytes:
    peak, data = max(abs(v) for v in samples), io.BytesIO()
    with wave.open(data, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(round(v / peak * 26000))) for v in samples))
    return data.getvalue()


def murmur() -> bytes:
    """Six seconds of many voices that say nothing, looping: hums with their overtones, cut into syllables."""
    rng, count = random.Random(21), RATE * 6
    out = [0.0] * count
    for _ in range(150):
        start, long, f, loud = rng.randrange(count), rng.uniform(0.09, 0.26), rng.uniform(95, 230), rng.uniform(0.25, 1)
        first, second, n = rng.uniform(350, 750), rng.uniform(900, 1900), 0
        parts = [(k, math.exp(-((f * k - first) / 160) ** 2) + 0.4 * math.exp(-((f * k - second) / 220) ** 2)) for k in range(1, 12)]
        parts = [(k, a) for k, a in parts if a > 0.03]
        n = int(RATE * long)
        for i in range(n):
            t = i / RATE
            hum = f * t * (1 - 0.25 * t)
            out[(start + i) % count] += loud * math.sin(math.pi * i / n) ** 1.5 * sum(a * math.sin(math.tau * k * hum) for k, a in parts)
    return wav(out)


def water() -> bytes:
    rng, count, a = random.Random(12), RATE * 3, 0.0
    soft = []
    for i in range(count + 2000):
        a += (rng.uniform(-1, 1) - a) * 0.35
        soft.append(a)
    out = [soft[i] if i >= 2000 else soft[i] * i / 2000 + soft[count + i] * (1 - i / 2000) for i in range(count)]
    for _ in range(260):
        start, f, n, loud = rng.randrange(count), rng.uniform(500, 1900), int(RATE * rng.uniform(0.012, 0.04)), rng.uniform(0.1, 0.45)
        for i in range(n):
            t = i / RATE
            out[(start + i) % count] += loud * math.sin(math.pi * i / n) * math.sin(math.tau * (f * t + f * 6 * t * t))
    return wav(out)


def bell() -> bytes:
    parts = ((0.5, 0.5, 0.7), (1, 1, 1), (1.2, 0.6, 1.4), (1.5, 0.4, 1.8), (2, 0.7, 2), (2.66, 0.35, 3), (4.1, 0.2, 5))
    return wav([min(1, i / 60) * sum(a * math.exp(-d * i / RATE) * math.sin(math.tau * 220 * f * i / RATE) for f, a, d in parts) for i in range(int(RATE * 3.5))])


def coins() -> bytes:
    out = [0.0] * int(RATE * 0.5)
    for start, f in ((0, 2300), (0.07, 2900), (0.13, 2550)):
        for i in range(int(start * RATE), len(out)):
            t = i / RATE - start
            out[i] += math.exp(-16 * t) * (math.sin(math.tau * f * t) + 0.5 * math.sin(math.tau * f * 2.76 * t))
    return wav(out)


def paving(x, y):
    """Setts in rows, each of its own shade; the same at both ends."""
    row = y // 16
    along = (x + (row % 2) * 16) % 128
    stone = random.Random(row * 31 + along // 32)
    if y % 16 < 1 or along % 32 < 1:
        return (116, 106, 94, 255)
    k = 0.88 + stone.random() * 0.2 + ((x * 7919 + y * 104729) % 997 % 7 - 3) * 0.006
    return tuple(min(255, round(c * k)) for c in (186, 172, 150)) + (255,)


def main() -> None:
    writer = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "macos-debug", "bin", "ayana_tests")
    if writer != "-" and not os.path.isfile(writer):
        sys.exit(f"{writer} isn't there: build the engine, or name its ayana_tests")
    rng = random.Random(8)
    agent = "  NavigationAgent { radius 0.32 height 1.5 }"
    things = [
        s.entity("Main Camera", "  CameraComponent { mode Perspective fovYDegrees 52 farPlane 140 bloomStrength 0.15 }", "  PostProcessing3D { ambientOcclusion 0.9 contrast 1.05 saturation 1.06 vignette 0.12 }", s.script("follow"), pos=(0, 4.9, 22), tag="MainCamera"),
        s.entity("Sun", "  Light { color (1 0.92 0.78) intensity 3 shadowDistance 55 }", rot=(-0.40, 0.33, 0.16, 0.84)),
        s.entity("Sky", "  Environment3D { skyTop (0.2 0.44 0.8) skyHorizon (0.74 0.84 0.92) clouds 0.35 ambientSky (0.5 0.58 0.7) ambientGround (0.36 0.31 0.26) ambientStrength 0.95 fogColor (0.78 0.84 0.9) fogDensity 0.0015 }"),
        s.entity("Navigation", "  NavigationMesh { agentRadius 0.35 agentHeight 1.6 cellSize 0.15 stepHeight 0.2 area (42 4 42) file " + s.asset("Scenes/Main.navmesh") + " }"),
        thing("Ground", "Cube", (0, -0.1, 0), (60, 0.2, 60), "paving", solid=True),
        *town(rng), *fountain(),
        *(part for i in range(len(STALLS)) for part in stall(i, rng)),
        *(person(f"Kind {i + 1}", i, agent, clip="Walk", pos=(-5 + i * 2, 0, 16), tag="Kind") for i in range(len(COATS))),
        person("Shopper", 0, "  NavigationAgent { radius 0.22 height 1.5 acceleration 40 avoid false }", f"  AudioSource {{ clip {s.asset('Sounds/coins.wav')} volume 0.7 playOnStart false }}", s.script("shopper"), pos=(0, 0, 14.5), rot=turn(UP, 180), tag="Player"),
        thing("Shopper Mark", "Cone", (0, 2.0, 0), (0.3, 0.36, 0.3), "mark", rot=turn(AHEAD, 180), parent="Shopper"),
        s.entity("Crowd", s.script("crowd"), f'  AudioSource {{ clip {s.asset("Sounds/murmur.wav")} caption "sound.crowd" volume 0.35 loop true }}'),
        *menu(),
    ]
    s.scene(*things)
    for name, text in (("crowd", CROWD), ("shopper", SHOPPER), ("follow", FOLLOW), ("bell", BELL), ("settings", SETTINGS)):
        s.file(f"Scripts/{name}.lua", text)
    for name, data in (("murmur", murmur()), ("water", water()), ("bell", bell()), ("coins", coins())):
        s.file(f"Sounds/{name}.wav", data)
    s.file("Textures/paving.png", png(128, 128, paving))
    s.file("Materials/paving.material", "base_color = 1 1 1\nbase_color_texture = Textures/paving.png\nroughness = 0.9\ntiling = 38 38\n")
    s.file("Materials/mark.material", "base_color = 1 0.8 0.2\nroughness = 0.5\nemissive = 1 0.7 0.1\nemissive_strength = 1.2\n")
    s.explorer()
    with open(os.path.join(ROOT, "samples", "LostGate", "Assets", "Models", "explorer.glb"), "rb") as fh:
        model = fh.read()
    for i, clothes in enumerate(COATS):
        if clothes:
            s.file(f"Models/person{i}.glb", dressed(model, *clothes))
    for i, language in enumerate(("en", "ar", "hi")):
        s.file(f"Localization/{language}.strings", "".join(f"{key} = {said[i]}\n" for key, said in TEXTS.items()))
    s.font()
    for font in ("NotoSansArabic-Regular.ttf", "NotoSansDevanagari-Regular.ttf", "Noto-OFL.txt", "NotoColorEmoji-Few.ttf", "NotoColorEmoji-OFL.txt"):  # for the characters that Inter doesn't have
        with open(os.path.join(ROOT, "tests", "fonts", font), "rb") as fh:
            s.file(f"Fonts/{font}", fh.read())
    s.project()
    if writer != "-":
        subprocess.run([writer, "--test-case=navigation: Market Day's*"], check=True, stdout=subprocess.DEVNULL, env={**os.environ, "AYANA_WRITE_NAVMESH": s.out})
    s.write("Assets/Scenes/Main.navmesh.meta", f"ayana-meta 1\nguid {s.guid('asset', 'Scenes/Main.navmesh')}\n")


if __name__ == "__main__":
    main()
