-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP -
-- then: shoot @GUN@
-- seconds: 22
-- A laser tower is told to shoot the turret of a hull, on a hardpoint that is targetable: the
-- turret is hurt and the hull is not.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" }, targetable = true } }

function script:Create()
	local gun, why = self:Build("@GUN@", "turret1")
	check.ok("the hull builds its turret", gun, why)
	if not gun then return check.done() end
	self:WaitUntil(function() return self:UnitOn("turret1").progress == 1 end, 6)
	local full, hull = gun.health, self.health
	self:WaitUntil(function() return (gun.health or 0) < full or self.health < hull end, 14)
	self:Sleep(3)
	local hurt, hullHurt = (gun.health or 0) < full, self.health < hull
	local said = "turret " .. tostring(gun.health) .. " of " .. full .. ", hull " .. self.health .. " of " .. hull
	check.ok("a shot at a targetable turret hurts it", hurt, said)
	check.ok("and not its hull", not hullHurt, said)
	check.done()
end
