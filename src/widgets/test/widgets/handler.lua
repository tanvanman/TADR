local w = Game.Widget{ name = "Endless handler" }
function w:Update() xpcall(function() while true do end end, function() while true do end end) end
