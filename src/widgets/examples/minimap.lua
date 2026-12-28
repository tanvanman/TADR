-- The minimap, at the size you like: drag its lower right corner. It shows TA's own picture, with
-- its dots, fog and radar, and everything you can do on TA's minimap you can do here.
local look = Game.Include("widgets/common/look.lua")

local widget = Game.Widget{
	name = "Minimap",
	description = "Any size: drag its lower right corner.",
	author = "TADR",
	replaces = "minimap",
	enabled = false,
}

local MARGIN, EDGE, GRIP, SMALLEST = 8, 4, 14, 100

function widget:Activate()
	self.size = self.saved.size
end

function widget:Place()
	local screenW, screenH = Game.screen.w, Game.screen.h
	local map = Game.MapImage()
	if not map then return end
	local size = self.size or math.min(screenW * 0.17, screenH * 0.3)
	size = math.max(SMALLEST, math.min(size, screenW / 2, screenH * 0.6))
	local scale = size / math.max(map.w, map.h)
	self.w, self.h = math.floor(map.w * scale), math.floor(map.h * scale)
	local x, y = look.Free()
	self.x, self.y = x + MARGIN + EDGE, y + MARGIN + EDGE
	return map
end

function widget:Draw()
	local map = self:Place()
	if not map then return end
	local x, y, w, h = self.x, self.y, self.w, self.h
	look.Panel(self, x - EDGE, y - EDGE, w + 2 * EDGE, h + 2 * EDGE)
	self:DrawImage(map, x, y, w, h)
	self:DrawCameraBox(x, y, w, h, 0xFFE070)
	self:PlaceMinimap(x, y, w, h)
	-- the corner to drag by
	local gx, gy = x + w + EDGE - 2, y + h + EDGE - 2
	local color = self.start and look.accent or look.dim
	for i = 3, 11, 4 do
		self:DrawLine(gx - i, gy, gx, gy - i, color)
	end
	self:Cover(gx - GRIP + 2, gy - GRIP + 2, GRIP, GRIP)
end

function widget:MouseDown(x, y, button)
	if button ~= "left" or not self.w then return end
	local right, bottom = self.x + self.w + EDGE, self.y + self.h + EDGE
	if Game.Inside(x, y, right - GRIP, bottom - GRIP, GRIP, GRIP) then
		self.start = { x = x, y = y, size = math.max(self.w, self.h) }
		return true
	end
end

function widget:MouseMove(x, y)
	local s = self.start
	self.size = math.floor(s.size + math.max(x - s.x, y - s.y))
end

function widget:MouseUp()
	self.start = nil
	self:Place()
	self:Save("size", math.max(self.w, self.h))
end
