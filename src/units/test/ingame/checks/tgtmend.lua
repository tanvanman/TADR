-- carrier: ARMTHOVR
-- stimulus: foe:@FOE@+ARMCV
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP -
-- part: FOE ARMANAC ../../matrix/foe.lua Weapon1=CORE_LIGHTLASER
-- then: mend ARMCV @GUN@
-- seconds: 30
-- A targetable turret is hurt by one enemy volley. The player selects a builder and right-clicks
-- the turret: the pointer finds the turret, not the hull, and the builder repairs it.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = { "@GUN@", targetable = true } }

function script:Create()
	check.ok("the hull builds its turret", self:BuildExtension("@GUN@", "turret1"))
	TA.WaitUntil(function() return self:Extension("turret1").role == "extension" end, 6)
	local gun = self:Extension("turret1")
	check.ok("the turret is hurt", TA.WaitUntil(function() return gun.health < gun.maxHealth end, 12))
	TA.Sleep(4)
	local left = gun.health
	TA.Sleep(3)
	check.eq("and stays so by itself", gun.health, left)
	check.ok("a builder sent with the pointer repairs it", TA.WaitUntil(function() return gun.health == gun.maxHealth end, 19), gun.health)
	check.done()
end
