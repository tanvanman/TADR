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
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" }, targetable = true } }

function script:Create()
	check.ok("the hull builds its turret", self:Build("@GUN@", "turret1"))
	self:WaitUntil(function() return self:UnitOn("turret1").progress == 1 end, 6)
	local gun = self:UnitOn("turret1")
	check.ok("the turret is hurt", self:WaitUntil(function() return gun.health < gun.maxHealth end, 12))
	self:Sleep(4)
	local left = gun.health
	self:Sleep(3)
	check.eq("and stays so by itself", gun.health, left)
	check.ok("a builder sent with the pointer repairs it", self:WaitUntil(function() return gun.health == gun.maxHealth end, 19), gun.health)
	check.done()
end
