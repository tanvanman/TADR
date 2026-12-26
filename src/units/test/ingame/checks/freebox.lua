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
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret2 = "@GUN@" }

function script:Create()
	TA.Sleep(0.5)
	local job, why = self:BuildExtension("@GUN@", "turret2")
	check.ok("a turret is built on the hardpoint", job ~= nil, why)
	TA.Sleep(4)
	local gun = self:Extension("turret2")
	check.ok("it is finished", gun ~= nil and gun.role == "extension", gun and gun.role)
	local unit, no = self:Become("@NEXT@")
	check.ok("the hull becomes a pad without hardpoints", unit ~= nil and unit.name == "@NEXT@", no)
	check.done()
end

return script
