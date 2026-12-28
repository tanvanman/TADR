local w = Game.Widget{ name = "Big text" }
function w:Update() return #("x"):rep(9000000) end
