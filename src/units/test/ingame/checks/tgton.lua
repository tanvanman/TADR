-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP -
-- then: shoot @GUN@
-- seconds: 22
-- A laser tower is told to shoot the turret of a hull, on a hardpoint that is targetable: the
-- turret is hurt and the hull is not.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = { "@GUN@", targetable = true } }

function script:Create()
	local job, why = self:BuildExtension("@GUN@", "turret1")
	check.ok("the hull builds its turret", job, why)
	if not job then return check.done() end
	TA.WaitUntil(function() return self:Extension("turret1").role == "extension" end, 6)
	local gun = self:Extension("turret1")
	local full, hull = gun.health, self:Health()
	TA.WaitUntil(function() return (gun.health or 0) < full or self:Health() < hull end, 14)
	TA.Sleep(3)
	local hurt, hullHurt = (gun.health or 0) < full, self:Health() < hull
	local said = "turret " .. tostring(gun.health) .. " of " .. full .. ", hull " .. self:Health() .. " of " .. hull
	check.ok("a shot at a targetable turret hurts it", hurt, said)
	check.ok("and not its hull", not hullHurt, said)
	check.done()
end
