-- More sizes of text than the host keeps fonts for: each is measured in its own size, the first again too.
local widget = Game.Widget{ name = "Fonts" }

function widget:Draw()
	local first = Game.TextSize("Commander", { size = 10 })
	local last = 0
	for size = 12, 132, 2 do
		local w = Game.TextSize("Commander", { size = size })
		assert(w > last, "size " .. size .. " is no wider than the one before")
		last = w
	end
	assert(Game.TextSize("Commander", { size = 10 }) == first, "the first size again is another")
end
return widget
