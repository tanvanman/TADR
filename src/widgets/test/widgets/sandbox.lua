local w = TA.Widget{ name = "Sandbox" }
local found = {}
for _, n in ipairs{ "io", "os", "package", "debug", "ffi", "jit", "require", "load", "loadstring", "dofile", "loadfile", "module", "collectgarbage", "newproxy" } do
	if _G[n] ~= nil then found[#found + 1] = n end
end
if string.dump then found[#found + 1] = "string.dump" end
print("reachable: " .. table.concat(found, " "))
print("outside", pcall(TA.Include, "widgets/../../x.lua"), pcall(TA.Include, "c:/x.lua"))
function w:Update() end
