-- carrier: ARMTHOVR
-- fire: hold
-- set: Builder=1 WorkerTime=3000 IsAirBase=1
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- then: box 0
-- seconds: 14
-- A hull that is an air pad, with a turret on a hardpoint: a selection box over both takes the hull
-- alone. The game lets a box take what stands on a pad, so that a player can call an aircraft off it.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret2 = "@GUN@" }

function script:Create()
	TA.Sleep(0.5)
	local job, why = self:BuildExtension("@GUN@", "turret2")
	check.ok("a turret is built on the hardpoint", job ~= nil, why)
	TA.Sleep(5)
	local gun = self:Extension("turret2")
	check.ok("it is finished before the box is drawn", gun ~= nil and gun.role == "extension", gun and gun.role)
	check.done()
end

return script
