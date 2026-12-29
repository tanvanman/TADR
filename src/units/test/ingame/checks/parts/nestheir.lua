-- What takes the place of checks/dronenano.lua's mothership.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK, boom1 = DOCK }

function script:Became(old, count)
	check.eq("three were hers", count, 3)
	self:Sleep(0.5)
	local drones = Game.Units{ host = self, role = "drone" }
	check.eq("all three are the new one's drones", #drones, 3)
	for _, drone in ipairs(drones) do
		check.ok("and do as it says", drone:Guard(self))
	end
	check.ok("they set out", self:WaitUntil(function()
		for _, drone in ipairs(drones) do if drone.layer ~= "air" then return end end
		return true
	end, 5))
	check.done()
end

return script
