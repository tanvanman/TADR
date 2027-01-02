-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100 MaxDamage=20000
-- part: NEXT ARMTHOVR heir.lua MaxDamage=20000
-- beside: other TOWER 160 -96 shoots @BIRD@
-- seconds: 40
-- see before: drone 1 carried
-- see after: aircraft true 0 carried
-- see later: aircraft true 0 carried
-- see hurt: own turret | copy *
-- see done: yes
-- A mothership becomes a unit whose dock takes drones of another type: the one aboard stays there as a
-- passenger, and is no drone on either machine: the other one's tower
-- hits it where it stands out from its carrier, though the dock says that its own drones are no targets.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }
local looks = {}
function looks.before(self)
	local drone = self:UnitOn("turret1")
	return drone.role, #Game.Units{ host = self, role = "drone" }, drone.layer
end
probe.on(script, looks)

function script:UnitFinished() self.made = true end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@BIRD@", "turret1")
	self:WaitUntil(function() return self.made end, 10)
	self:Sleep(1)
	probe.look(self, "before")
	probe.note(self, "ready")
	self:Become("@NEXT@")
end
return script
