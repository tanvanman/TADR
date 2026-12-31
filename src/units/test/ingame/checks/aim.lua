-- carrier: ARMLLT
-- stimulus: foes
-- fire: at_will
-- reach: 450
-- weapons: 8
-- seconds: 7
-- Eight weapons under one Aim, split by the script across three targets: the first weapon takes the
-- first building, the second the second, and so on around. The unit file gives the unit its weapons;
-- the script describes none.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, sleeve, barrel = Game.Pieces("base", "flare", "turret", "sleeve", "barrel")
local N = 8

local function byId(a, b) return a.id < b.id end

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	self.aims[weapon.index] = self.aims[weapon.index] + 1
	self:Sleep(0.1)
	return true
end

function script:Fire(weapon) self.shots[weapon.index] = self.shots[weapon.index] + 1 end
function script:FireFrom(weapon) self.from[weapon.index] = true return flare end
function script:AimFrom(weapon) return turret end

function script:ChooseTarget(weapon, targets)
	self.asked[weapon.index] = self.asked[weapon.index] + 1
	local sorted = {}
	for i = 1, #targets do sorted[i] = targets[i] end
	table.sort(sorted, byId)
	return sorted[(weapon.index - 1) % #sorted + 1]
end

function script:Create()
	self.aims, self.shots, self.asked, self.from = {}, {}, {}, {}
	for i = 1, N do self.aims[i], self.shots[i], self.asked[i] = 0, 0, 0 end
	self:Sleep(4)
	local foes = Game.Units{ owner = "enemy", near = self, within = 300 }
	table.sort(foes, byId)
	check.eq("the unit has eight weapons", #self.weapons, N)
	check.eq("three targets in reach", #foes, 3)
	local named, asked, aimed, fired, from, split, on = 0, 0, 0, 0, 0, 0, { 0, 0, 0 }
	for i = 1, N do
		local w = self.weapons[i]
		named = named + (w.index == i and w.name == "ARM_LIGHTLASER" and w.info.range > 200 and 1 or 0)
		asked = asked + (self.asked[i] >= 1 and 1 or 0)
		aimed = aimed + (self.aims[i] >= 1 and 1 or 0)
		fired = fired + (self.shots[i] >= 2 and 1 or 0)
		from = from + (self.from[i] and 1 or 0)
		local want = (i - 1) % 3 + 1
		if w.target == foes[want] then split, on[want] = split + 1, on[want] + 1 end
	end
	check.eq("each is the unit file's weapon, with its number", named, N)
	check.eq("ChooseTarget was asked for each", asked, N)
	check.eq("the one Aim was asked for each", aimed, N)
	check.eq("each weapon has the target the script gave it", split, N)
	check.eq("three weapons on the first building, three on the second, two on the third", table.concat(on, " "), "3 3 2")
	check.eq("each fired, more than once", fired, N)
	check.eq("each shot left from the piece FireFrom named for its weapon", from, N)
	local hurt = 0
	for i = 1, 3 do hurt = hurt + (foes[i].health < foes[i].maxHealth and 1 or 0) end
	check.eq("and all three buildings were hit", hurt, 3)
	check.done()
end
