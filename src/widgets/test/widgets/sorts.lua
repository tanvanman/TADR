local w = Game.Widget{ name = "Sorts for ever" }
local t = {}
function w:Update()
	for i = 1, 500000 do t[i] = (i * 7919) % 1000003 end
	while true do table.sort(t, function(a, b) return a > b end) table.sort(t) end
end
