local w = Game.Widget{ name = "Endless pattern" }
function w:Update() string.find(("a"):rep(40) .. "b", ("a-"):rep(40) .. "c") end
