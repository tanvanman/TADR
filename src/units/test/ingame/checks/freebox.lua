-- carrier: ARMTHOVR
-- fire: hold
-- set: Builder=1 WorkerTime=3000 IsAirBase=1
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- part: NEXT ARMTHOVR deck.lua IsAirBase=1
-- then: box 1 @NEXT@
-- seconds: 14
-- The other way round (hardbox): the hull becomes an air pad without hardpoints, and what was its
-- turret is a unit that stands on a pad, which a selection box takes again.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret2 = { holds = "extension", takes = { "@GUN@" } } }

function script:Create()
	self:Sleep(0.5)
	local gun, why = self:Build("@GUN@", "turret2")
	check.ok("a turret is built on the hardpoint", gun, why)
	self:Sleep(4)
	check.ok("it is finished", gun and gun.role == "extension" and gun.progress == 1, gun and gun.role)
	local unit, no = self:Become("@NEXT@")
	check.ok("the hull becomes a pad without hardpoints", unit and unit.name == "@NEXT@", no)
	check.done()
end

return script
