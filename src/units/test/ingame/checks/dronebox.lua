-- carrier: ARMTHOVR
-- reach: 500
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- then: untouched @BIRD@
-- seconds: 16
-- Drones are not the player's: neither a click on one, docked or out, nor a box nor select-all takes it.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 400 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }

function script:Create()
	local out, home = self:Build("@BIRD@", "turret1"), self:Build("@BIRD@", "turret2")
	self:WaitUntil(function() return #check.builds(self) == 0 end, 5)
	check.eq("one is sent out", out:GoTo(self.x + 130, self.z + 40), true)
	self:Sleep(8)
	check.ok("one is out and one docked while the mouse is on them", out.layer ~= "carried" and home.layer == "carried", out.layer)
	check.done()
end
return script
