-- What takes the place of checks/queue.lua's ship: a script with no hardpoints.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:Became(old)
	self:Sleep(0.2)
	check.eq("what the old unit had queued is not left in a queue nothing empties", #self.queue, 0)
	check.done()
end

return script
