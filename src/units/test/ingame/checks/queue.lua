-- carrier: ARMTSHIP
-- sea: yes
-- set: Builder=1 WorkerTime=600 BuildDistance=160
-- menus: ARMSY
-- builds: ARMPT
-- then: queue ARMPT
-- part: NEXT ARMTSHIP queued.lua
-- seconds: 20
-- A ship with a boat in its build queue becomes a type that builds nothing on its pieces: the
-- queue goes with it and is emptied there, where nothing would ever take the boat out of it.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

script.hardpoints = { arm1 = { holds = "build", takes = { "ARMPT" } } }
function script:ChooseHardpoint() return nil end      -- not now, each time: the boat stays queued

function script:Create()
	for _ = 1, 150 do
		if #self.queue > 0 then break end
		self:Sleep(0.1)
	end
	local queue = self.queue
	check.ok("the click in the build menu is queued", #queue == 1 and queue[1].name == "ARMPT", #queue)
	self:Sleep(2)                             -- the clicks of the other checks are over
	local unit, why = self:Become("@NEXT@")
	check.ok("the ship becomes a type with no hardpoints", unit, why)
end

return script
