-- carrier: ARMTHOVR
-- stimulus: hit
-- set: Builder=1 WorkerTime=3000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- seconds: 14
-- expect: ^the turret's script was told it is killed$
-- A hull under fire from a laser tower, with one turret on it: the turret is not hit apart from
-- its hull, and when the hull dies its script still has the turret, which dies with it.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = "@GUN@" }

function script:Create()
	TA.Sleep(0.3)
	local job, why = self:BuildExtension("@GUN@", "turret1")
	check.ok("a turret is built on a hull under fire", job ~= nil, why)
	if not job then return check.done() end
	TA.Sleep(1.2)
	local gun = self:Extension("turret1")
	check.ok("it is finished", gun ~= nil and gun.role == "extension")
	local full, least = gun.maxHealth, gun.health
	local mine = self:Health()
	for _ = 1, 20 do
		TA.Sleep(0.1)
		least = math.min(least, gun.health or 0)
	end
	check.ok("the hull is hit", self:Health() < mine, self:Health())
	check.eq("and its turret is not", least, full)
	self.gun = gun
end

function script:Killed(severity)
	check.eq("the dying hull's script still has its turret", self:Extension("turret1"), self.gun)
	check.done()
	return 1
end

return script
