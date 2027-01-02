-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100
-- lose ready: lost 09
-- seconds: 155
-- see ready: 0
-- see lost: own 1 | copy 0
-- see kept: drone true 1 carried
-- see done: yes
-- The word that a drone is made is lost on its way to the other machine, and the word of its build is not.
-- It is finished before its turn to be sent whole, so that machine makes it finished and aboard at once, and
-- has it as her drone still. Late, as no other probe makes a unit then (netfuncs.py, `lose`).
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }
local looks = {}
local function count(self) return #Game.Units{ host = self } end
looks.ready, looks.lost = count, count
function looks.kept(self)
	local drone = self:UnitOn("turret1")
	if not drone then return "none" end
	return drone.role, drone.host == self, #Game.Units{ host = self, role = "drone" }, drone.layer
end
probe.on(script, looks)

function script:Became()
	self:Sleep(115)
	if not self.mine then return end
	probe.look(self, "ready")
	self:Sleep(10)                          -- the test sees it, and has the other machine lose the word
	self:Build("@BIRD@", "turret1")
	probe.look(self, "lost")
	self:Sleep(14)                          -- within ten seconds the owner's machine sends the drone whole
	probe.look(self, "kept")
	probe.done(self)
end
return script
