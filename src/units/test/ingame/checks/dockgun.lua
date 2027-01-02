-- carrier: ARMTHOVR
-- stimulus: foes
-- fire: at_will
-- reach: 400
-- set: Builder=1 WorkerTime=30000
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 40
-- A docked drone shoots from a hardpoint that says fights, and is silent on one that does not.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local turret1 = Game.Pieces("turret1")
script.hardpoints = {
	turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 400, fights = true },
	turret2 = { holds = "drone", takes = { "@BIRD@" }, range = 400 },
}

local function foes(self)
	local sum = 0
	for _, foe in ipairs(Game.Units{ owner = "enemy", near = self, within = 250 }) do sum = sum + (foe.health or 0) end
	return sum
end

function script:Create()
	self:Sleep(0.3)
	local before = foes(self)
	local bird, why = self:Build("@BIRD@", "turret2")
	check.ok("a drone is built", bird, why)
	if not bird then return check.done() end
	check.ok("and finished", self:WaitUntil(function() return bird.progress == 1 end, 5))
	self:Sleep(4)
	check.eq("in this dock it does not shoot", foes(self), before)
	check.eq("Dock", bird:Dock("turret1"), true)
	check.ok("from one dock to another is a step", bird.hardpoint == "turret1" and bird.layer == "carried", bird.hardpoint)
	-- its guns point ahead: the dock turns it to the enemy
	local foe = Game.Units{ owner = "enemy", near = self, within = 250 }[1]
	self:Turn(turret1, "y", self:AngleTo(foe) - self.heading)
	self:Sleep(0.2)
	check.turned("a turned dock turns its drone", bird.heading, self:AngleTo(foe), 4)
	before = foes(self)
	-- it stays on the one of the three enemies its weapon has picked, which need not be that one
	local aim
	check.ok("and from there it hurts the enemy", self:WaitUntil(function()
		aim = bird.weapons[1].target
		if aim and aim.x then self:Turn(turret1, "y", self:AngleTo(aim) - self.heading) end
		return foes(self) < before
	end, 8), ("at last it aimed at %s, the enemies' health %d of %d"):format(tostring(aim), foes(self), before))
	check.eq("docked all the while", bird.layer, "carried")
	check.done()
end
return script
