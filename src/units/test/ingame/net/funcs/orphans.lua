-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 MaxDamage=150
-- builds: @STAY@ @DIES@
-- part: STAY ARMBRAWL orphan.lua BuildTime=3000 BuildCostEnergy=100
-- part: DIES ARMBRAWL orphan.lua BuildTime=3000 BuildCostEnergy=100
-- beside: other TOWER 0 -150 shoots @SELF@
-- reach: 500
-- seconds: 70
-- see out: 2 2 -> hardpoint.range
-- see livesP: nil -> hardpoint.orphans
-- see diedP: -
-- see diedQ: yes
-- see livesQ: -
-- see done: yes
-- A mothership that is shot while her drones are away: one dock's drone lives on and the other's dies.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	turret1 = { holds = "drone", takes = { "@STAY@" }, range = 400, orphans = "stay" },
	turret2 = { holds = "drone", takes = { "@DIES@" }, range = 400 },
}
local looks = {}
function looks.out(self)
	local out, hers = 0, 0
	for _, drone in ipairs(Game.Units{ host = self, role = "drone" }) do
		if drone.layer ~= "carried" and drone:DistanceTo(self) > 100 then out = out + 1 end
		if drone.host == self then hers = hers + 1 end
	end
	return out, hers
end
probe.on(script, looks)

function script:UnitFinished(drone) self.made = (self.made or 0) + 1 end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local one, two = self:Build("@STAY@", "turret1"), self:Build("@DIES@", "turret2")
	self:WaitUntil(function() return self.made == 2 end, 10)
	self:Sleep(1)
	one:GoTo(self.x + 200, self.z + 100)
	two:GoTo(self.x - 200, self.z + 100)
	self:Sleep(7)
	probe.look(self, "out")
	probe.done(self)
	probe.note(self, "ready")
end
return script
