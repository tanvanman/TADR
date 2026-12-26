-- What takes the place of checks/queue.lua's ship: a script with no ChooseBay and no hardpoints.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:Became(old)
	TA.Sleep(0.2)
	check.eq("what the old unit had queued is not left in a queue nothing empties", #self:Queue(), 0)
	check.done()
end

return script
