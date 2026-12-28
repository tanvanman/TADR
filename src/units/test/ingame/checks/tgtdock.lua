-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100 MaxDamage=3000
-- then: shoot @BIRD@
-- seconds: 26
-- A docked drone is hit by itself, as its dock says nothing else; told not to be, its mothership
-- takes the shots.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400 } }

function script:Create()
	local bird, why = self:Build("@BIRD@", "turret1")
	check.ok("the drone is begun", bird, why)
	if not bird then return check.done() end
	self:WaitUntil(function() return bird.progress == 1 end, 5)
	local hull, full = self.health, bird.health
	check.ok("a shot at it hurts it", self:WaitUntil(function() return bird.health < full end, 16), bird.health)
	self:Sleep(1)
	check.eq("and not its mothership", self.health, hull)
	check.eq("SetTargetable(false)", bird:SetTargetable(false), true)
	self:Sleep(0.5)
	local left = bird.health
	check.ok("now she takes the shots", self:WaitUntil(function() return self.health < hull end, 6), self.health)
	check.eq("and the drone none", bird.health, left)
	check.done()
end
return script
