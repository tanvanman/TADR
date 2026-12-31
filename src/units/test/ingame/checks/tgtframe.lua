-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=20
-- builds: ARMSTUMP
-- then: shoot ARMSTUMP
-- seconds: 26
-- A turret still under construction on a targetable hardpoint: it is shot off before it is
-- finished, which is a build that stopped, and the hull is not hurt.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "ARMSTUMP" }, targetable = true } }
local stopped, lost

function script:UnitCancelled(unit, hardpoint) stopped = hardpoint end
function script:UnitLost(unit, hardpoint) lost = hardpoint end

function script:Create()
	check.ok("the hull begins a turret", self:Build("ARMSTUMP", "turret1"))
	self:Sleep(8)
	local frame, hull = self:UnitOn("turret1"), self.health
	check.ok("which is not finished when the shots come", frame and frame.role == "extension" and frame.progress < 1, frame and frame.progress)
	check.ok("the frame is shot off", self:WaitUntil(function() return not self:UnitOn("turret1") end, 14))
	self:Sleep(0.2)
	check.eq("UnitCancelled is told", stopped, "turret1")
	check.eq("and no UnitLost", lost, nil)
	check.eq("the hull is not hurt", self.health, hull)
	check.done()
end
