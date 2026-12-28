-- carrier: ARMTHOVR
-- fire: hold
-- set: Builder=1 WorkerTime=3000 IsAirBase=1
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- then: box 0
-- seconds: 14
-- A hull that is an air pad, with a turret on a hardpoint: a selection box over both takes the hull
-- alone. The game lets a box take what stands on a pad, so that a player can call an aircraft off it.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret2 = { holds = "extension", takes = { "@GUN@" } } }

function script:Create()
	self:Sleep(0.5)
	local gun, why = self:Build("@GUN@", "turret2")
	check.ok("a turret is built on the hardpoint", gun, why)
	self:Sleep(5)
	check.ok("it is finished before the box is drawn", gun and gun.role == "extension" and gun.progress == 1, gun and gun.role)
	check.done()
end

return script
