-- Three pages to draw on (Sketchbook, D-375). A page is a texture this makes, and a table of which color each pixel has. What's drawn is written to a save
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
    return table.concat(rows, "\n") .. "\n"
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
