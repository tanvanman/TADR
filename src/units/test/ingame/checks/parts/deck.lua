-- What takes the place of checks/freebox.lua's hull: a pad with no hardpoint. What was a turret
-- stands on it as any unit it carries.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:Became(old)
	TA.Sleep(0.5)
	local carried = self:Carried()
	check.ok("the pad carries what was the hull's turret", #carried == 1 and carried[1].role ~= "extension", carried[1] and carried[1].role)
	check.done()
end

return script
