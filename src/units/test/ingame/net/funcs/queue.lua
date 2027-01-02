-- carrier: ARMTSHIP
-- sea: yes
-- menus: ARMSY
-- set: Builder=1 WorkerTime=60 BuildDistance=160
-- builds: ARMPT
-- then: queue ARMPT
-- seconds: 30
-- see chose: own arm1 | copy - -> script:ChooseHardpoint
-- see waits: own ARMPT 1 | copy nil nil -> .queue
-- see works: ARMPT -> .building
-- see progress: own true | copy * -> .buildProgress
-- see done: yes
-- The player's build queue is the owner's machine's; what comes of it is on both.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { arm1 = { holds = "build", takes = { "ARMPT" } } }
local looks = {}

function script:ChooseHardpoint() if not self.chose then self.chose = true probe.note(self, "chose", "arm1") end return self.open and "arm1" or nil end
function looks.waits(self) local q = self.queue[1] return q and q.name, q and q.count end
function looks.works(self) return self.building end
function looks.progress(self) local p = self.buildProgress return type(p) == "number" and p > 0 and p < 1 end
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.note(self, "ready")
	self:WaitUntil(function() return #self.queue > 0 end, 20)
	probe.look(self, "waits")
	self.open = true
	self:SetBuildStance(true)
	self:WaitUntil(function() return self.building end, 5)
	probe.look(self, "works")
	probe.look(self, "progress")
	probe.done(self)
end
return script
