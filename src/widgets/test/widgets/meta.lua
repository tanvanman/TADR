local w = TA.Widget{ name = "Metatable" }
setmetatable(w, { __index = function() error("from a metatable") end })
function w:Draw() TA.DrawBox(900, 10, 20, 20, 0x00FF00) end
