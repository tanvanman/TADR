-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=300
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=4000 BuildCostEnergy=100
-- seconds: 30
-- A frame begun on another hardpoint and moved to her dock is her drone there, and takes her orders once it
-- is finished. net/funcs/moved.lua is the same between two machines.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 }, turret2 = { holds = "build", takes = { "@BIRD@" } } }

function script:UnitFinished() self.made = true end
function script:Create()
	local frame, why = self:Build("@BIRD@", "turret2")
	check.ok("a frame", frame, why)
	if not frame then return check.done() end
	self:Sleep(1)
	check.eq("is no drone", frame.role, "build")
	check.eq("it is moved to the dock", self:Attach(frame, "turret1"), true)
	self:Sleep(0.2)
	check.eq("and is a drone", frame.role, "drone")
	check.ok("it is finished there", self:WaitUntil(function() return self.made end, 20), frame.progress)
	self:Sleep(0.2)
	check.eq("one drone", #Game.Units{ host = self, role = "drone" }, 1)
	check.eq("which takes her order", frame:GoTo(self.x + 120, self.z), true)
	check.done()
end
return script
