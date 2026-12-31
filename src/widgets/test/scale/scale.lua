-- Sizes at one and a half times: run on its own by host_test.py, 1024 x 600 pixels.
local widget = Game.Widget{ name = "Scale", enabled = true }
local function Near(a, b) return math.abs(a - b) < 0.01 end

function widget:Resized(w, h)
	assert(Near(w * Game.screen.scale, 1024) and Near(h * Game.screen.scale, 600), "the size it is told")
	self.resized = true
end

function widget:Draw()
	assert(self.resized, "Resized comes first")
	local w, h = Game.screen.w, Game.screen.h
	local x, y = Game.mouse.x, Game.mouse.y
	assert(Near(w * Game.screen.scale, 1024) and Near(h * Game.screen.scale, 600), "the screen")
	assert(Near(x * Game.screen.scale, 100) and Near(y * Game.screen.scale, 100), "the mouse")
	local small, large = Game.TextSize("Width", { size = 20 }), Game.TextSize("Width", { size = 40 })
	assert(large > 1.7 * small and large < 2.3 * small, "the size of text")
	-- two that touch: no gap and no overlap between them
	self:Cover(11, 11, 33, 20)
	self:Cover(44, 11, 33, 20)
end

function widget:MouseDown(x, y)
	assert(Near(x * Game.screen.scale, 300) and Near(y * Game.screen.scale, 201), "where the click was")
	return true
end
