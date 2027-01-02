-- What checks/stance.lua becomes: the same unit, whose file says roam.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
function script:Became()
	self:Sleep(0.5)
	check.stance(self, "roam")
	check.done()
end
return script
