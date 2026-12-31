local w = Game.Widget{ name = "Floods the log" }
function w:Update() for i = 1, 100000 do print("flood", i) end end
