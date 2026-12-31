-- carrier: ARMTHOVR
-- stimulus: hit
-- set: Builder=1 WorkerTime=3000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- seconds: 14
-- expect: ^the turret's script was told it is killed$
-- A hull under fire from a laser tower, with one turret on it: the turret is not hit apart from
-- its hull, and when the hull dies its script still has the turret, which dies with it.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" } } }

function script:Create()
	self:Sleep(0.3)
	local gun, why = self:Build("@GUN@", "turret1")
	check.ok("a turret is built on a hull under fire", gun, why)
	if not gun then return check.done() end
	self:Sleep(1.2)
	check.ok("it is finished", gun and gun.role == "extension" and gun.progress == 1)
	local full, least = gun.maxHealth, gun.health
	local mine = self.health
	for _ = 1, 20 do
		self:Sleep(0.1)
		least = math.min(least, gun.health or 0)
	end
	check.ok("the hull is hit", self.health < mine, self.health)
	check.eq("and its turret is not", least, full)
	self.gun = gun
end

function script:Killed(severity)
	check.eq("the dying hull's script still has its turret", self:UnitOn("turret1"), self.gun)
	check.done()
	return 1
end

return script
