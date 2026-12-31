-- What takes the place of checks/freebox.lua's hull: a pad with no hardpoint. What was a turret
-- stands on it as any unit it carries.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:Became(old)
	self:Sleep(0.5)
	local carried = Game.Units{ host = self }
	check.ok("the pad carries what was the hull's turret", #carried == 1 and carried[1].role ~= "extension", carried[1] and carried[1].role)
	check.done()
end

return script
