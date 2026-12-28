-- Everything the selected unit can build, from all of TA's build pages, and the orders it takes under
-- it: twelve to a page, or with every button where TA has it and the pages side by side. Each cell is one of TA's own buttons: a click here is a click there,
-- with Shift for five, the right button to take one away, and so on.
local look = Game.Include("widgets/common/look.lua")
local categories = Game.Include("widgets/common/categories.lua")

local widget = Game.Widget{
	name = "Build and order panel",
	description = "Large pictures, twelve to a page, sorted in groups, with keys if you turn them on.",
	author = "TADR",
	replaces = "sidepanel",
	enabled = false,
}

local GAP, PAD = 4, 8
local COLUMNS, ROWS = 4, 3
local CELL = 0.09                       -- a cell, of the height of the screen
local SIZE = 56                         -- a cell where TA has it
local BETWEEN = 8                       -- two of TA's pages side by side
local PAGER_W, SWITCH_W = 88, 22
local HEAD_H, TABS_H, TIP_H = 22, 24, 62
local KEYS = { "Q", "W", "E", "R", "A", "S", "D", "F", "Z", "X", "C", "V" }
local count = { size = 15, bold = true, shadow = true, align = "right", color = 0xFFFFFF }
local key = { size = 15, bold = true, shadow = true, align = "center", color = 0xFFE070 }
local head = { size = 12, shadow = true }
local tab = { size = 12, shadow = true, align = "center" }
local tip = { size = 13, shadow = true }
local name = { size = 15, bold = true, shadow = true, color = look.text }

function widget:Activate()
	self.gridKeys, self.asTA = self.saved.keys or false, self.saved.pages or false
	self.tabs, self.groups, self.own = {}, {}, {}
	self.sets, self.set = {}, 1         -- what each letter presses; the keys are on one set at a time
	self.page, self.pages = 1, 1
end

-- A long list has the categories over it. One of them picked, the grid has only that.
function widget:Pick(category)
	if category and self.groups[category] == 0 then return end
	self.category, self.set, self.page = category, 1, 1
	self:Redraw()
end

function widget:Filter(builds)
	local key = #builds .. (builds[1] and builds[1].unit or "")
	if key ~= self.list then self.list, self.category, self.set, self.page = key, nil, 1, 1 end
	self.sorted = #builds > #KEYS and not self.asTA
	if not self.sorted then return builds end
	local some = {}
	for i = 1, #categories do self.groups[i] = 0 end
	for _, b in ipairs(builds) do
		local c = categories.Of(b.unit)
		self.groups[c] = self.groups[c] + 1
		if c == self.category then some[#some + 1] = b end
	end
	return self.category and some or builds
end

function widget:Turn(by)
	self.page = (self.page - 1 + by) % self.pages + 1
	for i = #self.sets, 1, -1 do
		if self.sets[i].page == self.page then self.set = i end
	end
	self:Redraw()
end

-- The panel stands in the lower left corner. The room there is: as high as up to the minimap, as
-- wide as up to the unit info. Both can be TA's or a widget of any size. The unit info may come up
-- just after the panel, so its last place counts too.
local infoX, infoY
local function Room(left, bottom, freeY, freeW)
	local top, w = freeY + TIP_H, freeW * 0.4
	local map, info = Game.Part("minimap"), Game.Part("bottombar")
	if map then top = math.max(top, map.y + map.h) end
	if info then infoX, infoY = info.x, info.y end
	if infoX and infoY < bottom and infoX > left then w = math.min(w, infoX - left - 8) end
	return w, bottom - top - 8
end

local function Over(x, y, w, h)
	return Game.Inside(Game.mouse.x, Game.mouse.y, x, y, w, h)
end

-- TA's own picture of the button: an order's name and state ("FIRE AT WILL") are only there.
local function Picture(b, x, y)
	widget:DrawImage(b.image, x, y, b.w, b.h, b.disabled and 0.5 or 1)
	if not b.disabled and Over(x, y, b.w, b.h) then
		widget:DrawBox(x, y, b.w, b.h, look.accent, 1)
	end
	widget:PlaceButton(b, x, y, b.w, b.h)
end

-- Side by side, as many to a row as fit. draw is false to only measure. Returns the height.
local function Flow(list, x, y, width, draw)
	local atX, atY, rowH = 0, 0, 0
	for _, b in ipairs(list) do
		if atX > 0 and atX + b.w > width then
			atX, atY, rowH = 0, atY + rowH + GAP, 0
		end
		if draw then Picture(b, x + atX, y + atY) end
		atX, rowH = atX + b.w + GAP, math.max(rowH, b.h)
	end
	return #list > 0 and atY + rowH + GAP or 0
end

local function Build(b, x, y, w, h, hotkey)
	local size = math.min(w, h)
	local info = Game.UnitInfo(b.unit)
	local picture = info and info.image or b.image
	if picture then
		if w ~= h then widget:DrawBox(x, y, w, h, look.edge) end
		widget:DrawImage(picture, x + math.floor((w - size) / 2), y + math.floor((h - size) / 2), size, size, b.disabled and 0.35 or 1)
	else
		widget:DrawBox(x, y, w, h, look.edge)
		widget:DrawText(b.unit, x + 2, y + 2, { size = 10, color = look.text })
	end
	local over = Over(x, y, w, h)
	if b.held or (over and not b.disabled) then
		widget:DrawBox(x, y, w, h, b.held and 0xFFFFFF or look.accent, 2)
	end
	if hotkey then
		widget:DrawBox(x + w - 18, y + 1, 17, 17, look.back)
		widget:DrawText(hotkey, x + w - 9, y + 1, key)
	end
	if b.queued > 0 then widget:DrawText(tostring(b.queued), x + w - 4, y + h - 19, count) end
	widget:PlaceButton(b, x, y, w, h)
	return over
end

-- Four across and three down, as the keys are, and a page for every twelve. The size is a share of
-- the screen's height, and less where the orders below leave no room for it. Returns the pages, each
-- a list of cells, their width and height, and what the letters press: here the same lists.
local function OneGrid(builds, w, h)
	local pitch = math.floor(math.min(Game.screen.h * CELL + GAP, w / COLUMNS, h / ROWS))
	local pages = {}
	for i, b in ipairs(builds) do
		local page, at = math.ceil(i / #KEYS), (i - 1) % #KEYS
		pages[page] = pages[page] or { page = page }
		pages[page][at + 1] = { button = b, x = at % COLUMNS * pitch, y = math.floor(at / COLUMNS) * pitch, w = pitch - GAP, h = pitch - GAP }
	end
	if #pages == 0 then return { {} }, 0, 0, {} end
	return pages, COLUMNS * pitch, ROWS * pitch, pages
end

-- Every button where TA has it, its pages side by side and then below each other. A letter is for
-- the same place as on the keyboard: four across two pages, three down.
local function AsTA(builds, w, h)
	local left, top, right, bottom = math.huge, math.huge, 0, 0
	local index, blocks = {}, 0
	for _, b in ipairs(builds) do
		left, top = math.min(left, b.x), math.min(top, b.y)
		right, bottom = math.max(right, b.x + b.w), math.max(bottom, b.y + b.h)
		if not index[b.page] then index[b.page], blocks = blocks, blocks + 1 end
	end
	if blocks == 0 then return { {} }, 0, 0, {} end
	local columns, rows = math.ceil((right - left) / 64), math.ceil((bottom - top) / 64)
	-- one of TA's pixels here; a page taller than the room gets smaller pictures
	local unit = (SIZE + GAP) / 64 * math.max(0.6, math.min(1, h / (rows * (SIZE + GAP))))
	local blockW, blockH = columns * 64 * unit + BETWEEN, rows * 64 * unit + BETWEEN
	local down = math.max(1, math.floor((h + BETWEEN) / blockH))
	local across = math.max(1, math.min(math.max(2, math.ceil(blocks / down)), blocks, math.floor((w + BETWEEN) / blockW)))
	local pages, sets, known, rest = { {} }, {}, {}, {}
	for _, b in ipairs(builds) do
		local i = index[b.page]
		local page, at = math.floor(i / (across * down)) + 1, i % (across * down)
		local blockX, blockY = at % across, math.floor(at / across)
		local x, y = b.x - left, b.y - top
		local cell = { button = b, x = math.floor(blockX * blockW + x * unit + 0.5), y = math.floor(blockY * blockH + y * unit + 0.5) }
		cell.w = math.floor(blockX * blockW + (x + b.w) * unit + 0.5) - cell.x - GAP
		cell.h = math.floor(blockY * blockH + (y + b.h) * unit + 0.5) - cell.y - GAP
		pages[page] = pages[page] or {}
		table.insert(pages[page], cell)
		local column, row = blockX * columns + math.floor(x / 64), blockY * rows + math.floor(y / 64)
		local name = ("%d %d %d"):format(page, math.floor(row / 3), math.floor(column / 4))
		if not known[name] then
			known[name] = { page = page }
			sets[#sets + 1] = known[name]
		end
		local letter = row % 3 * 4 + column % 4 + 1
		if known[name][letter] then rest[#rest + 1] = { page, cell } else known[name][letter] = cell end
	end
	for _, r in ipairs(rest) do                                 -- half-size buttons share a place
		local last = sets[#sets]
		if not last.rest or last.page ~= r[1] or #last == #KEYS then
			last = { page = r[1], rest = true }
			sets[#sets + 1] = last
		end
		last[#last + 1] = r[2]
	end
	blocks = math.min(blocks, across * down)
	return pages, math.min(blocks, across) * blockW - BETWEEN, math.ceil(blocks / across) * blockH - BETWEEN, sets
end

-- What the cell under the pointer would build, over the panel.
local function Tip(unit, x, y, w)
	local t = Game.UnitInfo(unit)
	if not t then return end
	local costs = ("Metal %s   Energy %s"):format(look.Short(t.metal), look.Short(t.energy))
	w = math.max(w, 2 * PAD + math.max(Game.TextSize(t.title or unit, name), Game.TextSize(t.description or "", tip), Game.TextSize(costs, tip)))
	y = y - TIP_H - GAP
	look.Panel(widget, x, y, w, TIP_H)
	widget:DrawText(t.title or unit, x + PAD, y + 5, name)
	tip.color = look.text
	widget:DrawText(costs, x + PAD, y + 24, tip)
	tip.color = look.dim
	widget:DrawText(t.description or "", x + PAD, y + 41, tip)
end

-- What the keys do now, or that there are some. Clicking it turns them on and off.
function widget:Head(x, y, w)
	local text = "Grid keys: off"
	if self.gridKeys then
		text = "Keys: Q to V"
		if self.sorted and not self.category then
			text = "Keys: Z, X, C or V"
		elseif self.asTA and #self.sets > 1 then
			text = text .. ", B: more"
		elseif self.sorted then
			text = text .. ", Back: all"
		end
	end
	if self.pages > 1 then
		w = w - PAGER_W
		local a = { x = x + w + 4, y = y - 2, w = PAGER_W - 4, h = HEAD_H - 2 }
		self.next = a
		self:DrawBox(a.x, a.y, a.w, a.h, look.edge, 1)
		tab.color = Over(a.x, a.y, a.w, a.h) and 0xFFFFFF or look.text
		self:DrawText(("%sPage %d/%d >"):format(self.gridKeys and not self.asTA and "B  " or "", self.page, self.pages), a.x + a.w / 2, y, tab)
	end
	-- two little pages: every button where TA has it, or twelve to a page
	w = w - SWITCH_W
	local a = { x = x + w + 2, y = y, w = SWITCH_W - 4, h = HEAD_H - 4 }
	local over = Over(a.x, a.y, a.w, a.h)
	for i = 0, 11 do
		self:DrawBox(a.x + i % 4 * 4 + math.floor(i % 4 / 2) * 2, a.y + 3 + math.floor(i / 4) * 4, 3, 3, self.asTA and look.accent or over and look.text or look.dim)
	end
	self.layout = a
	if over then text = self.asTA and "TA's pages: on" or "TA's pages: off" end
	self.switch = { x = x, y = y, w = w, h = HEAD_H - 4 }
	head.color = (self.gridKeys or Over(x, y, w, HEAD_H - 4)) and look.text or look.dim
	self:DrawText(text, x, y, head)
end

function widget:Tabs(x, y, w)
	local each = (w + GAP) / #categories
	for i, c in ipairs(categories) do
		local t = { x = math.floor(x + (i - 1) * each), y = y, w = math.floor(each - GAP), h = TABS_H - GAP }
		self.tabs[i] = t
		local on, text = self.category == i, c.name
		if self.gridKeys and not self.category then text = c.key .. " " .. text end
		self:DrawBox(t.x, t.y, t.w, t.h, on and look.accent or look.edge, not on and 1 or nil)
		tab.color = self.groups[i] == 0 and look.edge or (on or Over(t.x, t.y, t.w, t.h)) and 0xFFFFFF or look.dim
		self:DrawText(text, t.x + t.w / 2, t.y + 3, tab)
	end
end

-- The mod's own letters, while the grid keys are off. Its pages use the same ones again, so a letter
-- is for the cell you see, else for the first in the list; an order that has it too keeps it.
-- Returns the letter of each cell that has one.
function widget:Own(page, builds, taken)
	local letters, own = {}, {}
	self.own = own
	if self.gridKeys then return letters end
	for _, c in ipairs(page) do
		local k = c.button.key
		if k and not taken[k] and not own[k] then own[k], letters[c] = c.button, k end
	end
	for _, b in ipairs(builds) do
		if b.key and not taken[b.key] then own[b.key] = own[b.key] or b end
	end
	return letters
end

function widget:Draw()
	local builds, whole = Game.BuildButtons()
	local shown = self:Filter(builds)
	-- with every build in the grid, TA's panel can stay on the orders
	local orders, pages, taken = {}, {}, {}
	local arrows = not (self:KeepOrders() or (whole and #builds > 0))
	for _, b in ipairs(Game.PanelButtons()) do
		if b.kind == "page" then
			if arrows then pages[#pages + 1] = b end
		-- PATCH, EMPTY: the plates mods put where a page has no button
		elseif b.kind ~= "build" and not b.name:find("PATCH") and not b.name:find("EMPTY") then
			orders[#orders + 1] = b
			if b.key and not b.disabled then taken[b.key] = true end
		end
	end
	self.switch, self.layout, self.tabs, self.next, self.area = nil, nil, {}, nil, nil
	self.sets, self.own = {}, {}
	if #builds + #pages + #orders == 0 then return end

	local keys = self.gridKeys and (self.category or not self.sorted)
	local freeX, freeY, freeW, freeH = look.Free()
	local headH = HEAD_H + (self.sorted and TABS_H or 0)
	local narrow = COLUMNS * (SIZE + GAP) - GAP
	local rest = Flow(pages, 0, 0, narrow) + Flow(orders, 0, 0, narrow) + headH + 2 * PAD - GAP
	local left, bottom = freeX + 8, math.floor(freeY + freeH - 8)
	local roomW, roomH = Room(left, bottom, freeY, freeW)
	local cells, gridW, gridH, sets = (self.asTA and AsTA or OneGrid)(shown, roomW - 2 * PAD + GAP, roomH - rest)
	self.pages, self.sets = #cells, sets
	self.page, self.set = math.min(self.page, #cells), math.max(1, math.min(self.set, #sets))
	local inner = math.max(narrow, math.ceil(gridW) - GAP)
	local buildH = #builds > 0 and headH + math.ceil(gridH) or 0
	local pagesH, ordersH = Flow(pages, 0, 0, inner), Flow(orders, 0, 0, inner)
	local w, h = inner + 2 * PAD, pagesH + buildH + ordersH + 2 * PAD - GAP
	local top = bottom - h
	look.Panel(widget, left, top, w, h)
	self.area = { x = left, y = top, w = w, h = h }
	local x, y, under = left + PAD, top + PAD, nil

	Flow(pages, x, y, inner, true)
	y = y + pagesH
	if #builds > 0 then
		self:Head(x, y, inner)
		if self.sorted then self:Tabs(x, y + HEAD_H, inner) end
		local letters = self:Own(cells[self.page], builds, taken)
		for i, letter in ipairs(keys and KEYS or {}) do
			local cell = sets[self.set] and sets[self.set][i]
			if cell then letters[cell] = letter end
		end
		for _, c in ipairs(cells[self.page]) do
			if Build(c.button, x + c.x, y + headH + c.y, c.w, c.h, letters[c]) then under = c.button.unit end
		end
		y = y + buildH
	end
	Flow(orders, x, y, inner, true)
	if under then Tip(under, left, top, w) end
end

function widget:MouseDown(x, y, button)
	if button ~= "left" then return end
	local s = self.switch
	if s and Game.Inside(x, y, s.x, s.y, s.w, s.h) then
		self.gridKeys = not self.gridKeys
		self:Save("keys", self.gridKeys)
		return true
	end
	s = self.layout
	if s and Game.Inside(x, y, s.x, s.y, s.w, s.h) then
		self.asTA = not self.asTA
		self:Save("pages", self.asTA)
		self:Pick(nil)
		return true
	end
	s = self.next
	if s and Game.Inside(x, y, s.x, s.y, s.w, s.h) then
		self:Turn(1)
		return true
	end
	for i, t in ipairs(self.tabs) do
		if Game.Inside(x, y, t.x, t.y, t.w, t.h) then
			self:Pick(self.category ~= i and i or nil)
			return true
		end
	end
end

function widget:MouseWheel(x, y, notches)
	local a = self.area
	if self.pages > 1 and a and Game.Inside(x, y, a.x, a.y, a.w, a.h) then
		self:Turn(notches > 0 and -1 or 1)
		return true
	end
end

-- The mod's own letters, or the grid keys. Either comes before TA's own meaning of those letters while
-- there is something to build. With the grid keys a long list takes two: the group, then the cell.
function widget:KeyDown(pressed, shift, ctrl, alt)
	if ctrl or alt or #self.sets == 0 then return end
	if not self.gridKeys then
		local b = self.own[pressed]
		if b then b:Press() end
		return b ~= nil
	end
	if pressed == "B" and self.pages > 1 and not self.asTA then
		self:Turn(1)
		return true
	end
	if self.sorted and not self.category then
		for i, c in ipairs(categories) do
			if c.key == pressed then
				self:Pick(i)
				return true
			end
		end
		return
	end
	if self.sorted and pressed == "Backspace" then
		self:Pick(nil)
		return true
	end
	if pressed == "B" and #self.sets > 1 then
		self.set = self.set % #self.sets + 1
		self.page = self.sets[self.set].page
		self:Redraw()
		return true
	end
	for i, letter in ipairs(KEYS) do
		if letter == pressed then
			local cell = self.sets[self.set][i]
			if cell and not cell.button.disabled then cell.button:Press() end
			return true
		end
	end
end
