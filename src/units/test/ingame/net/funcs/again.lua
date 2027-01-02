-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100
-- part: NEXT ARMTHOVR again.lua
-- seconds: 40
-- see before: drone 1 carried
-- see between: aircraft 0 carried
-- see after: aircraft 0 carried
-- see done: yes
-- A mothership becomes a unit that takes no drones and then what she was, with the same one aboard: her
-- dock takes its type again, and it is a passenger all the same, on both machines.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }
local looks = {}
function looks.before(self)
	local rider = self:UnitOn("turret1")
	return rider and rider.role, #Game.Units{ host = self, role = "drone" }, rider and rider.layer
end
looks.after = looks.before
probe.on(script, looks)

function script:UnitFinished() self.made = true end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	if self:UnitOn("turret1") then          -- the second time
		probe.look(self, "after")
		return probe.done(self)
	end
	self:Build("@BIRD@", "turret1")
	self:WaitUntil(function() return self.made end, 10)
	self:Sleep(1)
	probe.look(self, "before")
	self:Become("@NEXT@")
end
return script
