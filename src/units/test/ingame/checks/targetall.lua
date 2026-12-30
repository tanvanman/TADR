-- carrier: ARMLLT
-- stimulus: foes
-- fire: at_will
-- reach: 450
-- set: Weapon2=ARM_LIGHTLASER Weapon3=ARM_LIGHTLASER
-- seconds: 8
-- A ChooseTarget that sets the targets of the unit's other weapons: each of those goes through the
-- engine's target setter while the engine is in it for the first weapon.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local flare, turret = Game.Pieces("flare", "turret")

function script:Aim(weapon, heading, pitch) return false end
function script:FireFrom(weapon) return flare end
function script:AimFrom(weapon) return turret end

function script:ChooseTarget(weapon, targets)
	if weapon ~= self.weapons[1] then return weapon.target or targets[1] end
	local far = targets[#targets]
	self.asked = self.asked + 1
	self.set2 = self.weapons[2]:SetTarget(targets[1])
	self.set3 = self.weapons[3]:SetTarget(far)
	self.near, self.far = targets[1], far
	return far
end

function script:Create()
	self.asked = 0
	check.eq("it has three weapons", #self.weapons, 3)
	check.ok("it is asked", self:WaitUntil(function() return self.asked > 0 end, 6), self.asked)
	check.ok("two targets differ", self.near ~= self.far)
	check.ok("both are set", self.set2 and self.set3, self.set2, self.set3)
	check.eq("the first takes what it was told", self.weapons[1].target, self.far)
	check.eq("the second what the first gave it", self.weapons[2].target, self.near)
	check.eq("and so the third", self.weapons[3].target, self.far)
	check.done()
end
return script
