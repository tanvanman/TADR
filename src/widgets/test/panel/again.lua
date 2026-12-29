-- A table of options whose __index draws, far off the screen, until the host's room for what a widget
-- draws (64 things at first, then twice as many) is exactly full: the call that reads the table must
-- ask for room again. Run by host_test.py with panel.lua.
local widget = Game.Widget{ name = "Again", enabled = true, images = { nine = "widgets/images/nine.png" } }

function widget:Draw()
	local nine = self.images.nine
	local drawn = 0
	local function box(n) for i = 1, n do self:DrawBox(5000, 5000, 1, 1, 0xFFFFFF) end drawn = drawn + n end
	local function filling(room)
		local once = false
		return setmetatable({}, { __index = function()
			if not once then once = true; box(room - drawn) end
		end })
	end
	self:DrawImage(nine, 5000, 5000, 1, 1, filling(64)); drawn = drawn + 1
	self:DrawAnimation(nine, 5000, 5000, filling(128)); drawn = drawn + 1
	self:DrawPanel(nine, 5000, 5000, 100, 60, filling(256)); drawn = drawn + 1
	self:DrawText("again", 5000, 5000, filling(512)); drawn = drawn + 1
	box(3500)
end
return widget
