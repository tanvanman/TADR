-- What Game.Include refuses under scripts/ (host_test.c, Includer).
local script = Game.UnitScript{}
local tried = {}
for name, path in pairs{ own = "scripts/tank.lua", text = "scripts/common/helper.txt", empty = "scripts//helper.lua", deep = "scripts/a/b/c/d/e/f.lua" } do
	tried[name] = { pcall(Game.Include, path) }
end
function script:Create()
	for name, got in pairs(tried) do print(name, got[1], got[2]) end
end
return script
