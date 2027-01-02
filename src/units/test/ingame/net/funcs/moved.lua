-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=300
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=4000 BuildCostEnergy=100
-- seconds: 45
-- see begun: build 0 true
-- see docked: drone 1 true
-- see finished: drone 1 false
-- see done: yes
-- A frame begun on another hardpoint and moved to her dock is her drone there, on both machines.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 }, turret2 = { holds = "build", takes = { "@BIRD@" } } }
local looks = {}
local function state(self, frame) return frame.role, #Game.Units{ host = self, role = "drone" }, frame.progress < 1 end
looks.begun, looks.docked, looks.finished = state, state, state
probe.on(script, looks)

function script:UnitFinished() self.made = true end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local frame = self:Build("@BIRD@", "turret2")
	self:Sleep(1)
	probe.look(self, "begun", frame)
	self:Attach(frame, "turret1")
	self:Sleep(1)
	probe.look(self, "docked", frame)
	self:WaitUntil(function() return self.made end, 25)
	self:Sleep(1)
	probe.look(self, "finished", frame)
	probe.done(self)
end
return script
