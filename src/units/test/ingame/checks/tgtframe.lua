-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=20
-- builds: ARMSTUMP
-- then: shoot ARMSTUMP
-- seconds: 26
-- A turret still under construction on a targetable hardpoint: it is shot off before it is
-- finished, which is a build that stopped, and the hull is not hurt.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = { "ARMSTUMP", targetable = true } }
local stopped, lost

function script:BuildStopped(job) stopped = job.hardpoint end
function script:ExtensionLost(hardpoint) lost = hardpoint end

function script:Create()
	check.ok("the hull begins a turret", self:BuildExtension("ARMSTUMP", "turret1"))
	TA.Sleep(8)
	local frame, hull = self:Extension("turret1"), self:Health()
	check.eq("which is a frame when the shots come", frame and frame.role, "frame")
	check.ok("the frame is shot off", TA.WaitUntil(function() return not self:Extension("turret1") end, 14))
	TA.Sleep(0.2)
	check.eq("BuildStopped is told", stopped, "turret1")
	check.eq("and no ExtensionLost", lost, nil)
	check.eq("the hull is not hurt", self:Health(), hull)
	check.done()
end
