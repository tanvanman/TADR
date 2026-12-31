local w = Game.Widget{ name = "Eats memory" }
function w:Draw() local t = {} for i = 1, 1e9 do t[i] = ("x"):rep(1000) .. i end end
