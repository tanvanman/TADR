local w = Game.Widget{ name = "Sandbox" }
local found = {}
for _, n in ipairs{ "io", "os", "package", "debug", "ffi", "jit", "require", "load", "loadstring", "dofile", "loadfile", "module", "collectgarbage", "newproxy" } do
	if _G[n] ~= nil then found[#found + 1] = n end
end
if string.dump then found[#found + 1] = "string.dump" end
print("reachable: " .. table.concat(found, " "))
print("outside", pcall(Game.Include, "widgets/../../x.lua"), pcall(Game.Include, "c:/x.lua"))
print("xpcall", xpcall(function(a, b) return a + b end, print, 2, 3))
print("xpcall", xpcall(function() error("oops", 0) end, function(e) return "handled " .. e end))
function w:Update() end
