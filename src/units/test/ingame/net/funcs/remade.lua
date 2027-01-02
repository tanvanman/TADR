-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=100
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=5000 BuildCostEnergy=100
-- remake begun: @SELF@
-- remake frame: @BIRD@
-- remake back: @SELF@
-- seconds: 110
-- see begun: drone true
-- see frame: drone true 1 true
-- see docked: drone true 1 false
-- see away: drone true 1 false
-- see back: carried
-- see kept: own drone true 1 carried true | copy *
-- see done: yes
-- The other machine's engine destroys its copy of a unit and makes it again, which happens in games: the
-- mothership's while she builds a drone, then the drone's, then hers with the drone in its dock. That engine
-- tells the owner's machine each time to let the drone go, and that it was hit as its carrier died: it stays,
-- whole. And the new copies are mothership and drone as the first ones were, while the word of the build
-- came to the first alone.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }
local looks = {}
function looks.begun(self, drone) return drone.role, drone.host == self end
function looks.frame(self, drone) return drone.role, drone.host == self, #Game.Units{ host = self, role = "drone" }, drone.progress < 1 end
looks.docked, looks.away = looks.frame, looks.frame
function looks.back(self, drone) return drone.layer end
function looks.kept(self, drone) return drone.role, drone.host == self, #Game.Units{ host = self, role = "drone" }, drone.layer, drone.health == drone.maxHealth end
probe.on(script, looks)

function script:UnitFinished() self.made = true end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local drone = self:Build("@BIRD@", "turret1")
	self:Sleep(2)
	probe.look(self, "begun", drone)
	self:Sleep(24)                          -- within ten seconds the owner's machine sends her whole, and then the frame
	probe.look(self, "frame", drone)
	self:WaitUntil(function() return self.made end, 40)
	self:Sleep(1)
	probe.look(self, "docked", drone)
	drone:GoTo(self.x + 150, self.z)
	self:Sleep(5)
	probe.look(self, "away", drone)
	drone:Dock("turret1")
	self:WaitUntil(function() return drone.layer == "carried" end, 12)
	self:Sleep(1)
	probe.look(self, "back", drone)
	self:Sleep(13)
	probe.look(self, "kept", drone)
	probe.done(self)
end
return script
