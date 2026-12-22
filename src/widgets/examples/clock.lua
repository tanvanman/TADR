-- The game clock, in a small box that can be dragged anywhere.
local widget = TA.Widget{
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
	local s = math.floor(TA.GameTime())
	if s >= 3600 then
		return ("%d:%02d:%02d"):format(s / 3600, s / 60 % 60, s % 60)
	end
	return ("%d:%02d"):format(s / 60, s % 60)
end

function widget:Start()
	self.x, self.y = TA.Load("x"), TA.Load("y")
end

-- The screen's size changed, or the widget just started: stay on it.
function widget:Resize(w, h)
	self.w = TA.TextSize("0:00:00", style) + 2 * PAD
	self.h = SIZE + 2 * PAD
	self.x = math.max(0, math.min(self.x or w - self.w - 8, w - self.w))
	self.y = math.max(0, math.min(self.y or 40, h - self.h))
end

function widget:Draw()
	TA.DrawBox(self.x, self.y, self.w, self.h, TA.Color(0, 0, 0, 0.55))
	TA.DrawBox(self.x, self.y, self.w, self.h, self.drag and 0x7FC0F0 or 0x59626C, 1)
	style.color = TA.Paused() and 0xE8C060 or 0xFFFFFF
	TA.DrawText(Text(), self.x + self.w / 2, self.y + PAD, style)
	TA.CoverArea(self.x, self.y, self.w, self.h)
end

function widget:MouseDown(x, y, button)
	if button == "left" and TA.Inside(x, y, self.x, self.y, self.w, self.h) then
		self.drag = { x = x - self.x, y = y - self.y }
		TA.Redraw()
		return true
	end
end

function widget:MouseMove(x, y)
	self.x, self.y = x - self.drag.x, y - self.drag.y
	self:Resize(TA.ScreenSize())
	TA.Redraw()
end

function widget:MouseUp()
	self.drag = nil
	TA.Save("x", self.x)
	TA.Save("y", self.y)
	TA.Redraw()
end
