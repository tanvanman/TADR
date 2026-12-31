-- The game clock, in a small box that can be dragged anywhere.
local widget = Game.Widget{
	name = "Game clock",
	description = "How long the game has run. Drag it to move it.",
	author = "TADR",
	layer = 10,
	enabled = false,
	refresh = 0.25,
}

local PAD, SIZE = 8, 18
local style = { size = SIZE, bold = true, shadow = true, align = "center" }

local function Text()
	local s = math.floor(Game.time)
	if s >= 3600 then
		return ("%d:%02d:%02d"):format(s / 3600, s / 60 % 60, s % 60)
	end
	return ("%d:%02d"):format(s / 60, s % 60)
end

function widget:Activate()
	self.x, self.y = self.saved.x, self.saved.y
end

-- The screen's size changed, or the widget just started: stay on it.
function widget:Resized(w, h)
	self.w = Game.TextSize("0:00:00", style) + 2 * PAD
	self.h = SIZE + 2 * PAD
	self.x = math.max(0, math.min(self.x or w - self.w - 8, w - self.w))
	self.y = math.max(0, math.min(self.y or 40, h - self.h))
end

function widget:Draw()
	self:DrawBox(self.x, self.y, self.w, self.h, Game.Color(0, 0, 0, 0.55))
	self:DrawBox(self.x, self.y, self.w, self.h, self.drag and 0x7FC0F0 or 0x59626C, 1)
	style.color = Game.paused and 0xE8C060 or 0xFFFFFF
	self:DrawText(Text(), self.x + self.w / 2, self.y + PAD, style)
	self:Cover(self.x, self.y, self.w, self.h)
end

function widget:MouseDown(x, y, button)
	if button == "left" and Game.Inside(x, y, self.x, self.y, self.w, self.h) then
		self.drag = { x = x - self.x, y = y - self.y }
		self:Redraw()
		return true
	end
end

function widget:MouseMove(x, y)
	self.x, self.y = x - self.drag.x, y - self.drag.y
	self:Resized(Game.screen.w, Game.screen.h)
	self:Redraw()
end

function widget:MouseUp()
	self.drag = nil
	self:Save("x", self.x)
	self:Save("y", self.y)
	self:Redraw()
end
