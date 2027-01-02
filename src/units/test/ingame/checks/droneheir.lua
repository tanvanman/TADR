-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- part: NEXT ARMTHOVR otherdock.lua
-- seconds: 20
-- A mothership becomes a unit whose dock takes drones of another type: the one aboard stays there as a
-- passenger, and is no drone. net/funcs/heir.lua is the same between two machines.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }

function script:UnitFinished() self.made = true end
function script:Create()
	self:Sleep(0.1)
	self:Build("@BIRD@", "turret1")
	check.ok("a drone", self:WaitUntil(function() return self.made end, 10))
	check.eq("it is hers", #Game.Units{ host = self, role = "drone" }, 1)
	self:Sleep(0.5)
	local unit, why = self:Become("@NEXT@")
	check.ok("Become", unit, why)
end
return script
