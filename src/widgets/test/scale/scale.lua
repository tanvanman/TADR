-- Sizes at one and a half times: run on its own by host_test.py, 1024 x 600 pixels.
local widget = TA.Widget{ name = "Scale", enabled = true }
local function Near(a, b) return math.abs(a - b) < 0.01 end

function widget:Resize(w, h)
	assert(Near(w * TA.Scale(), 1024) and Near(h * TA.Scale(), 600), "the size it is told")
	self.resized = true
end

function widget:Draw()
	assert(self.resized, "Resize comes first")
	local w, h = TA.ScreenSize()
	local x, y = TA.MousePosition()
	assert(Near(w * TA.Scale(), 1024) and Near(h * TA.Scale(), 600), "the screen")
	assert(Near(x * TA.Scale(), 100) and Near(y * TA.Scale(), 100), "the mouse")
	local small, large = TA.TextSize("Width", { size = 20 }), TA.TextSize("Width", { size = 40 })
	assert(large > 1.7 * small and large < 2.3 * small, "the size of text")
	-- two that touch: no gap and no overlap between them
	TA.CoverArea(11, 11, 33, 20)
	TA.CoverArea(44, 11, 33, 20)
end

function widget:MouseDown(x, y)
	assert(Near(x * TA.Scale(), 300) and Near(y * TA.Scale(), 201), "where the click was")
	return true
end
