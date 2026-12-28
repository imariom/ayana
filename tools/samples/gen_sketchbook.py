#!/usr/bin/env python3
"""Writes the Sketchbook sample (TODO 6.2, D-375): three pages to draw on, pixel by pixel. The colors and the first page's drawing are data files that a
script reads; the pages are textures that it draws; what the player drew is a save file.

    python tools/samples/gen_sketchbook.py

Writes samples/Sketchbook/. Run it again after changing something here; the output is the same every time.
"""

import json
import math

from kit import Sample, png, rect, vec, words

s = Sample("Sketchbook")
WIDE, HIGH = 96, 60

COLORS = [("Paper", 0xF6F0E0), ("Ink", 0x2B2A3A), ("Red", 0xD8504A), ("Orange", 0xEE9A48), ("Yellow", 0xF6D768), ("Leaf", 0x78B159),
          ("Pine", 0x3B7A57), ("Sky", 0x8FCBE6), ("Sea", 0x3F7FB5), ("Earth", 0x94694A)]
PAPER, INK, RED, ORANGE, YELLOW, LEAF, PINE, SKY, SEA, EARTH = range(10)


def drawing() -> str:
    """A lighthouse by the sea, a row of digits for each row of the page: which color each pixel has."""
    def at(x, y):
        # The lighthouse, on a rock.
        if 62 <= x < 74:
            left, right = 63 + (y - 16) * 0.0, 73
            slope = (44 - y) * 0.07
            if 18 <= y < 44 and 62.5 + slope <= x <= 73.5 - slope:
                return RED if (y // 5) % 2 else PAPER
        if 12 <= y < 18 and 65 <= x <= 71:
            return YELLOW if 13 <= y < 17 and x not in (65, 68, 71) else INK
        if 8 <= y < 12 and abs(x - 68) <= (y - 7):
            return RED
        if y == 18 and 63 <= x <= 73:
            return INK
        if y >= 43 - 5 * math.exp(-((x - 69) / 12) ** 2) and y >= 40 and abs(x - 69) < 22 - (50 - y) * 0.8 and y < 50:
            return EARTH if (x * 7 + y * 13) % 11 else INK
        # A boat, with its sail.
        if 40 <= y < 44 and 20 + (y - 40) <= x <= 38 - (y - 40):
            return EARTH
        if x == 29 and 24 <= y < 40:
            return INK
        if 26 <= y < 39 and 30 <= x <= 30 + (y - 26) * 0.6:
            return ORANGE
        if 29 <= y < 39 and 28 - (y - 29) * 0.55 <= x < 29:
            return PAPER
        # Sea and sky.
        if y >= 42:
            wave = y - 42 + 1.2 * math.sin(x * 0.45 + y)
            return SKY if (y % 5 == 3 and (x + y * 3) % 17 < 6) else SEA if wave > 0 else SKY
        if (x - 14) ** 2 + (y - 13) ** 2 <= 40:
            return YELLOW
        for cx, cy, r in ((40, 12, 5), (46, 10, 7), (53, 13, 5), (84, 20, 4), (89, 18, 6)):
            if (x - cx) ** 2 / 1.6 + (y - cy) ** 2 * 1.7 <= r * r and y <= cy + 2:
                return PAPER
        if y in (15, 16) and x in (24, 25, 27, 28) and (y == 15) == (x in (24, 28)):
            return INK  # a gull
        return SKY
    return "\n".join("".join(str(at(x, y)) for x in range(WIDE)) for y in range(HIGH)) + "\n"


BOOK = """-- Three pages to draw on (Sketchbook, D-375). A page is a texture this makes, and a table of which color each pixel has. What's drawn is written to a save
-- file when the brush is lifted, as text: a row of digits for each row of pixels, like the drawing in Data.
local WIDE, HIGH, PAGES = 96, 60, 3

local colors = {} -- from Data/colors.json
local pages = {} -- each: picture (the texture's name), dots (row by row), before (the dots before the last stroke)
local now, ink, size = 1, 1, 1 -- the page, the color and the brush
local last -- where the brush was in the last frame, while it's down
local copying -- the drawing that's being drawn by itself, and how far it is

local function dot(page, x, y, color)
    if x < 0 or y < 0 or x >= WIDE or y >= HIGH then return end
    local at = y * WIDE + x + 1
    if page.dots[at] == color then return end -- only what's different is drawn
    page.dots[at] = color
    texture.set_pixel(page.picture, x, y, colors[color + 1])
end

local function brush(page, x, y, color)
    local r = size - 1
    for dy = -r, r do
        for dx = -r, r do
            if dx * dx + dy * dy <= r * r + 1 then dot(page, x + dx, y + dy, color) end
        end
    end
end

-- From the last place to this one, so that a quick stroke has no gaps.
local function stroke(page, from, to, color)
    local steps = math.max(math.abs(to.x - from.x), math.abs(to.y - from.y), 1)
    for i = 0, steps do
        brush(page, math.floor(from.x + (to.x - from.x) * i / steps + 0.5), math.floor(from.y + (to.y - from.y) * i / steps + 0.5), color)
    end
end

local function digits(page)
    local rows = {}
    for y = 0, HIGH - 1 do rows[y + 1] = table.concat(page.dots, "", y * WIDE + 1, (y + 1) * WIDE) end
    return table.concat(rows, "\\n") .. "\\n"
end

local function read(page, text)
    local y = 0
    for row in string.gmatch(text, "%d+") do
        for x = 0, WIDE - 1 do dot(page, x, y, tonumber(string.sub(row, x + 1, x + 1)) or 0) end
        y = y + 1
    end
end

-- How many pixels of the page aren't paper. Not local, so that others can read it.
drawn = 0

local function count()
    drawn = 0
    for _, c in ipairs(pages[now].dots) do
        if c ~= 0 then drawn = drawn + 1 end
    end
end

local function keep(n)
    count()
    save.write("page-" .. n .. ".txt", digits(pages[n]))
end

local function turn_to(self, n)
    now = n
    self.SpriteRenderer.texture = pages[n].picture
    save.set("page", n)
    count()
    scene.find("Chosen Page").position = scene.find("Page " .. n).position
end

local function choose(n)
    ink = n
    local box = scene.find("Colors")
    scene.find("Chosen Color").position = box.position + vec((n - (#colors - 1) / 2) * box.scale.x, 0, 0)
end

function on_start(self)
    for i, c in ipairs(json.decode(assets.read_text("Data/colors.json"))) do colors[i] = vec(c.color[1], c.color[2], c.color[3]) end
    local row = texture.create("colors", #colors, 1)
    for i, c in ipairs(colors) do texture.set_pixel(row, i - 1, 0, c) end
    scene.find("Colors").SpriteRenderer.texture = row

    for n = 1, PAGES do
        local page = { picture = texture.create("page " .. n, WIDE, HIGH), dots = table.create(WIDE * HIGH, 0) }
        texture.fill(page.picture, 0, 0, WIDE, HIGH, colors[1])
        pages[n] = page
        scene.find("Page " .. n).SpriteRenderer.texture = page.picture -- the small one shows the same texture, so it changes along
        local kept = save.read("page-" .. n .. ".txt")
        if kept then
            read(page, kept)
            print("Page " .. n .. " is as you left it")
        elseif n == 1 then
            copying = { text = string.gsub(assets.read_text("Data/lighthouse.txt"), "%s", ""), row = 0 }
        end
    end
    turn_to(self, save.get("page", 1))
    choose(1)
end

-- The drawing that comes with the game, a row in each frame, as if somebody drew it.
local function copy_on()
    for x = 0, WIDE - 1 do
        local at = copying.row * WIDE + x + 1
        dot(pages[1], x, copying.row, tonumber(string.sub(copying.text, at, at)))
    end
    copying.row = copying.row + 1
    if copying.row >= HIGH then copying = nil end
end

local function under_mouse(self)
    local at, scale = input.mouse_world() - self.position, self.SpriteRenderer.pixelsPerUnit
    return { x = math.floor(at.x * scale + WIDE / 2), y = math.floor(HIGH / 2 - at.y * scale) }
end

function on_update(self, dt)
    if copying then copy_on() end
    local page = pages[now]

    local pressed = input.mouse_pressed("left") or input.mouse_pressed("right")
    local at = under_mouse(self)
    if pressed then
        if at.x >= 0 and at.y >= 0 and at.x < WIDE and at.y < HIGH then
            if copying and now == 1 then -- whoever draws on it wants all of it
                while copying do copy_on() end
            end
            page.before = table.clone(page.dots)
            last = at
        elseif input.mouse_pressed("left") then
            local mouse, box = input.mouse_world(), scene.find("Colors")
            local n = math.floor((mouse.x - box.position.x) / box.scale.x + #colors / 2)
            if math.abs(mouse.y - box.position.y) < box.scale.y / 2 and n >= 0 and n < #colors then choose(n) end
            for i = 1, PAGES do
                local small = mouse - scene.find("Page " .. i).position
                if math.abs(small.x) < 1.5 and math.abs(small.y) < 0.95 then turn_to(self, i) end
            end
        end
    end
    if last then
        if input.mouse_down("left") or input.mouse_down("right") then
            stroke(page, last, at, input.mouse_down("right") and 0 or ink)
            last = at
        else
            last = nil
            keep(now)
        end
    end

    local wheel = input.wheel().y
    if wheel ~= 0 then size = math.clamp(size + (wheel > 0 and 1 or -1), 1, 5) end
    for n = 1, PAGES do
        if input.pressed(tostring(n)) and not last then turn_to(self, n) end
    end
    if input.pressed("z") and page.before and not last then
        local before = page.before
        page.before = table.clone(page.dots) -- so that Z again brings it back
        for i = 1, WIDE * HIGH do dot(page, (i - 1) % WIDE, (i - 1) // WIDE, before[i]) end
        keep(now)
    end
    if input.pressed("c") and not last then
        page.before = table.clone(page.dots)
        if now == 1 then copying = nil end
        for i = 1, WIDE * HIGH do dot(page, (i - 1) % WIDE, (i - 1) // WIDE, 0) end
        keep(now)
    end

    -- The brush, where it will draw.
    local tip = scene.find("Brush")
    tip.active = at.x >= 0 and at.y >= 0 and at.x < WIDE and at.y < HIGH
    local scale = self.SpriteRenderer.pixelsPerUnit
    tip.position = self.position + vec((at.x + 0.5 - WIDE / 2) / scale, (HIGH / 2 - at.y - 0.5) / scale, 0)
    local across = (size * 2 - 1) / scale
    tip.scale = vec(across, across, 1)
end
"""


def desk(x, y):
    """Boards, seen from above."""
    board = y // 32
    grain = 7 * math.sin((x * (1 + board % 3) * 2 * math.pi / 128) + board * 2) * math.sin(y * 0.9 + 2 * math.sin(x * 2 * math.pi / 128))
    k = (0.45 if y % 32 == 0 else 1.0) * (0.92 + 0.05 * (board * 7 % 4))
    return tuple(int(max(0, min(255, (c + grain) * k))) for c in (104, 72, 54)) + (255,)


def shape(kind, size, color, order, more="") -> str:
    return f"  Shape2D {{ kind {kind} size {vec(*size)} color {vec(*color)} order {order} {more} }}"


def main() -> None:
    def picture(per_unit, order):
        return f"  SpriteRenderer {{ pixelsPerUnit {per_unit} order {order} }}"
    page = (-1.6, 0.55)
    things = [
        s.entity("Camera", "  CameraComponent { mode Orthographic2D viewHeight 9 pixelPerfect false }", tag="MainCamera"),
        s.entity("Desk", shape("Rectangle", (24, 14), (1, 1, 1, 1), -20, f"texture {s.asset('Textures/desk.png')} textureSize (4 4)")),
        s.entity("Shade", shape("Rectangle", (12.1, 7.6), (0.08, 0.04, 0.03, 0.55), -3, "outline 0.02 outlineColor (0.08 0.04 0.03 0.55) glow 0.45"), pos=(page[0] + 0.12, page[1] - 0.16)),
        s.entity("Book", picture(8, 0), s.script("book"), pos=page),
        s.entity("Brush", shape("Rectangle", (1, 1), (0, 0, 0, 0), 9, "filled false outline 0.12 outlineColor (0.17 0.16 0.23 0.9)"), active=False),
        s.entity("Colors", picture(1, 1), pos=(page[0], -3.88), scale=(0.95, 0.62, 1)),
        s.entity("Chosen Color", shape("Rectangle", (1.05, 0.74), (0, 0, 0, 0), 3, "filled false rounding 0.08 outline 0.09 outlineColor (1 1 1 1)"), pos=(page[0], -3.88)),
        s.entity("Chosen Page", shape("Rectangle", (2.82, 1.8), (1, 1, 1, 1), -1, "rounding 0.06"), pos=(6.2, 3.1)),
    ]
    for n in range(3):
        things.append(s.entity(f"Page {n + 1}", picture(36, 1), pos=(6.2, 3.1 - n * 2.05)))
    things += [
        s.entity("Interface", "  UiCanvas { resolution (1280 720) order 0 }"),
        s.entity("Help", rect((-138, -98), (228, 150), (1, 1)), words("Draw with the mouse\nRight button: erase\nWheel: brush size\n1 2 3: pages\nZ: undo   C: clear", 17, "Left", (1, 0.94, 0.86, 0.85)), parent="Interface"),
    ]
    s.scene(*things)
    s.file("Scripts/book.lua", BOOK)
    s.file("Data/colors.json", json.dumps([{"name": n, "color": [round((c >> k & 255) / 255, 3) for k in (16, 8, 0)]} for n, c in COLORS], indent=1) + "\n")
    s.file("Data/lighthouse.txt", drawing())
    s.file("Textures/desk.png", png(128, 128, desk))
    s.font()
    s.project()


if __name__ == "__main__":
    main()
