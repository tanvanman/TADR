-- What it draws takes far longer than the call that asked for it: a picture in another size each time, thousands of times.
local widget = Game.Widget{ name = "Heavy", enabled = true }

function widget:Draw()
	for i = 1, 4000 do self:DrawImage(Game.MapImage(), 0, 0, 4000 - i % 90, 4000) end
end
return widget
