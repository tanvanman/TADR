-- For renderer_test.py: a solid plate that hides the map from the pointer, a half see-through one, and a ring around the third place.
local widget = Game.Widget{ name = "Plates", description = "For a test.", layer = 1, enabled = false }

local SIDE = 160

function widget:Draw()
	self:DrawBox(400, 300, SIDE, SIDE, 0x2060A0)
	self:Cover(400, 300, SIDE, SIDE)
	self:DrawBox(700, 300, SIDE, SIDE, Game.Color(0, 0, 0, 0.5))
	self:DrawCircle(1080, 680, 78, 0xFFFFFF, 1)
end
