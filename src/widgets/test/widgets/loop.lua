local w = Game.Widget{ name = "Endless loop" }
function w:Update() while true do pcall(function() while true do end end) end end
