-- self:... finds the widget's functions by a metatable, which a file cannot put its own in place of
local w = Game.Widget{ name = "Metatable" }
setmetatable(w, { __index = function() error("from a metatable") end })
function w:Draw() self:DrawBox(900, 10, 20, 20, 0x00FF00) end
