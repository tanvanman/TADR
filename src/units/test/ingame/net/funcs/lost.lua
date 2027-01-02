-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100 MaxDamage=60
-- beside: other TOWER 200 -50 shoots @BIRD@
-- reach: 500
-- seconds: 60
-- see out: @BIRD@ drone - true 1
-- see lost: turret1 @BIRD@ nil -> script:UnitLost
-- see kept: 0
-- see done: yes
-- A drone that is shot down while it is away: both machines know whose it is, and tell her that it is lost.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }
local looks = {}
function looks.out(self, drone)
	return drone.name, drone.role, drone.hardpoint or "-", drone.host == self, #Game.Units{ host = self, role = "drone" }
end
function looks.kept(self) return #Game.Units{ host = self } end
probe.on(script, looks)

function script:UnitFinished(drone) self.drone = drone end
function script:UnitLost(drone, hardpoint) self.lost = true probe.note(self, "lost", hardpoint, drone.name, drone.health) end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@BIRD@", "turret1")
	self:WaitUntil(function() return self.drone end, 10)
	self:Sleep(1)
	self.drone:GoTo(self.x + 140, self.z + 70)
	self:Sleep(6)
	probe.look(self, "out", self.drone)
	probe.note(self, "ready")
	self:WaitUntil(function() return self.lost end, 30)
	self:Sleep(1)
	probe.look(self, "kept")
	probe.done(self)
end
return script
