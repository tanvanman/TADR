-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100
-- lose ready: lost 0A
-- seconds: 175
-- see ready: 0
-- see lost: own 1 | copy 0
-- see kept: drone true 1 carried
-- see done: yes
-- As unheard.lua, and it is the message that takes the drone aboard that is lost: the word of the build finds the
-- unit beside its mother there, and that machine has it aboard only once it is finished. After unheard.lua is done.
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
	self:Sleep(136)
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
