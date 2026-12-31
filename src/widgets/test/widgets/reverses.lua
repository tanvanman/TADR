local w = Game.Widget{ name = "Reverses for ever" }
function w:Update()
	local text = ("x"):rep(3000000)
	while true do text:reverse() end
end
