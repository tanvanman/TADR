-- carrier: ARMLLT
-- stimulus: foes
-- fire: at_will
-- reach: 450
-- seconds: 14
-- One weapon steered by its script: which target it takes (ChooseTarget, SetTarget, ClearTarget),
-- when it may shoot (CanFire), and what the script reads of it. Three enemy buildings stand in reach.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, sleeve, barrel = Game.Pieces("base", "flare", "turret", "sleeve", "barrel")

local function away(self, unit)         -- map pixels between the unit and another
	local x, z = self.x, self.z
	local ux, uz = unit.x, unit.z
	return math.sqrt((ux - x) ^ 2 + (uz - z) ^ 2)
end

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	self.aims = self.aims + 1
	self:Turn(turret, "y", heading, 300)
	self:WaitTurn(turret, "y")
	return true
end

function script:Fire(weapon)
	self.shots = self.shots + 1
	if not self.reloadSeen then
		self:Sleep(0.04)
		self.reloadSeen, self.loadedSeen = weapon.reloadLeft, weapon.reloadLeft == 0
	end
end

function script:FireFrom(weapon) return flare end
function script:AimFrom(weapon) return turret end

function script:CanFire(weapon)
	self.fireAsked = self.fireAsked + 1
	self.fireWeapon = weapon
	return not self.hold
end

function script:ChooseTarget(weapon, targets)
	self.asked = self.asked + 1
	if self.asked == 1 then
		self.offered, self.sorted, self.allHit, self.sameWeapon = #targets, true, true, weapon == self.weapons[1]
		for i = 1, #targets do self.allHit = self.allHit and weapon:CanHit(targets[i]) end
		for i = 3, #targets do self.sorted = self.sorted and away(self, targets[i - 1]) <= away(self, targets[i]) end
	end
	if self.mode == "none" then return nil end
	if self.mode == "first" then return targets[1] end
	local farthest = targets[1]
	for i = 2, #targets do
		if away(self, targets[i]) > away(self, farthest) then farthest = targets[i] end
	end
	return farthest
end

function script:Create()
	self.aims, self.shots, self.asked, self.fireAsked, self.mode = 0, 0, 0, 0, "far"
	local w = self.weapons[1]
	self:Sleep(2.5)

	-- what a script reads
	local foes, all = Game.Units{ owner = "enemy", near = self, within = 300 }, Game.Units{ owner = "enemy", near = self }
	check.eq("the enemies within a distance: the three buildings", #foes, 3)
	check.ok("nearest first", #foes == 3 and away(self, foes[1]) < away(self, foes[2]) and away(self, foes[2]) < away(self, foes[3]))
	check.ok("and without one: every enemy the owner sees, the same nearest", #all >= 3 and all[1] == foes[1], #all)
	check.eq("the unit has an entry for its weapon though the script describes none", #self.weapons, 1)
	check.eq("weapon.name", w.name, "ARM_LIGHTLASER")
	local info = w.info
	check.ok("weapon.info is the weapon file's facts", info and info.range > 200 and info.reload > 0 and info.damage > 0 and info.turret
		and info == Game.WeaponInfo("arm_lightlaser"), info and info.range)
	check.ok("CanHit: the three in reach", w:CanHit(foes[1]) and w:CanHit(foes[2]) and w:CanHit(foes[3]))
	check.eq("CanHit: not the unit itself", w:CanHit(Game.Unit(self.id)), false)
	local last = all[#all]
	check.ok("CanHit: none past the weapon's range", away(self, last) <= info.range or not w:CanHit(last), away(self, last))

	-- ChooseTarget
	check.ok("ChooseTarget was asked for the weapon, with the three it can hit", self.asked >= 1 and self.sameWeapon and self.offered == 3
		and self.allHit, tostring(self.asked) .. " " .. tostring(self.offered))
	check.ok("after the game's own pick, the nearest first", self.sorted)
	check.eq("the weapon took the one the script chose: the farthest", w.target, foes[3])
	check.ok("and shot it, and no other", self.shots >= 1 and foes[3].health < foes[3].maxHealth and foes[1].health == foes[1].maxHealth
		and foes[2].health == foes[2].maxHealth, self.shots)
	check.ok("a weapon reloads after its shot, for the weapon file's time", self.loadedSeen == false and self.reloadSeen > 0
		and self.reloadSeen <= info.reload + 0.05, tostring(self.reloadSeen) .. " of " .. info.reload)

	-- CanFire
	self.hold = true
	self:Sleep(0.5)
	local shots, asked = self.shots, self.fireAsked
	self:Sleep(2)
	check.eq("CanFire's false holds every shot", self.shots, shots)
	check.ok("the weapon is asked again while it stays loaded and aimed", self.fireAsked - asked >= 20 and self.fireWeapon == w, self.fireAsked - asked)
	check.ok("held, it is loaded", w.reloadLeft == 0 and w.reloadLeft == 0)
	check.eq("and keeps its target", w.target, foes[3])
	self.hold = false
	self:Sleep(1)
	check.ok("it fires again once CanFire lets it", self.shots > shots, self.shots - shots)

	-- SetTarget
	self.mode = "first"
	asked = self.asked
	local health = foes[1].health
	check.eq("SetTarget takes a unit the weapon can hit", w:SetTarget(foes[1]), true)
	self:Sleep(1.5)
	check.eq("the game aims the weapon at the script's target", w.target, foes[1])
	check.ok("and shoots it", foes[1].health < health, foes[1].health)
	local aims = self.aims
	check.eq("the same target set again", w:SetTarget(foes[1]), true)
	self:Sleep(0.1)
	check.ok("does not start the aim over", self.aims - aims <= 1, self.aims - aims)
	check.eq("ChooseTarget is not asked for a weapon whose target the script set", self.asked, asked)
	local taken, why = w:SetTarget(Game.Unit(self.id))
	check.ok("SetTarget refuses what the weapon cannot hit, and says so", taken == false and type(why) == "string", why)
	check.eq("which leaves the target", w.target, foes[1])

	-- ClearTarget, and a weapon kept silent
	self.mode = "none"
	asked = self.asked
	check.eq("ClearTarget", w:ClearTarget(), true)
	check.eq("leaves the weapon no target", w.target, nil)
	self:Sleep(0.3)
	shots = self.shots
	self:Sleep(2.5)
	check.eq("a ChooseTarget that gives nothing keeps it so", w.target, nil)
	check.eq("and the weapon silent", self.shots, shots)
	check.ok("it is asked again later, not at every tick", self.asked - asked >= 1 and self.asked - asked <= 8, self.asked - asked)
	self.mode = "first"
	self:Sleep(2)
	check.ok("with an answer again the weapon has a target and shoots", w.target ~= nil and self.shots > shots, self.shots - shots)
	check.done()
end
