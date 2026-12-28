local w = Game.Widget{ name = "Deep through gsub" }
function w:Update() local function f() return (("x"):gsub("x", f)) end f() end
