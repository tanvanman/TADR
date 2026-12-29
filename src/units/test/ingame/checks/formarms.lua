-- carrier: ARMSTUMP
-- stimulus: attack
-- reach: 500
-- seconds: 24
-- set: Weapon1=ARM_LIGHTCANNON SightDistance=200
-- part: SLOW ARMBULL none Objectname=ARMSTUMP Weapon1=ARM_LIGHTCANNON Weapon2=EMG FootprintX=3 FootprintZ=3 SightDistance=500
-- part: AIRC ARMBRAWL none Objectname=ARMSTUMP cruisealt=60
-- part: SHIP CORPT none Objectname=ARMSTUMP
-- part: OTHER ARMFAV none Weapon1==Weapon1
-- expect: script.forms: other cannot be @OTHER@: its model is
-- script.forms: what a unit that attacks does with other weapons and another footprint, on the ground
-- and in the air; a form that cannot stand where the unit is; and one of another model.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{ weapons = { {}, {} } }
local flare, turret = Game.Pieces("flare", "turret")
script.forms = {
	quick = { unit = "@SELF@" },
	slow = { unit = "@SLOW@" },
	air = { unit = "@AIRC@" },
	sea = { unit = "@SHIP@" },
	other = { unit = "@OTHER@" },
}
local shots = 0
function script:Aim() return true end
function script:Fire() shots = shots + 1 end
function script:FireFrom() return flare end
function script:AimFrom() return turret end

local function fires(self, seconds)
	local before = shots
	return self:WaitUntil(function() return shots > before end, seconds)
end

function script:Create()
	check.ok("it attacks", fires(self, 6))
	local target = self.order and self.order.unit
	check.ok("on an order", target, self.order and self.order.kind)
	local first, second = self.weapons[1], self.weapons[2]
	check.eq("with one weapon", second.name, nil)

	local got, why = self:Become("sea")
	check.ok("no ship on land", got == false and why:find("@SHIP@ cannot stand here", 1, true), why)
	got, why = self:Become("other")
	check.ok("no form of another model", got == false and why:find("@OTHER@ cannot be a form of this unit", 1, true), why)

	self:WaitUntil(function() return first.reloadLeft > 0.7 end, 5)
	local left = first.reloadLeft
	check.eq("slow", self:Become("slow"), self)
	self:Sleep(0.1)
	check.eq("is the other unit", self.name, "@SLOW@")
	check.eq("with a second weapon", second.name, "EMG")
	check.eq("and the first it had", first.name, "ARM_LIGHTCANNON")
	check.ok("whose reload goes on", left > 0.7 and first.reloadLeft > 0 and first.reloadLeft < left, tostring(left) .. " " .. tostring(first.reloadLeft))
	check.ok("the attack goes on", self.order and self.order.unit == target, self.order and self.order.kind)
	check.ok("and fires", fires(self, 6))

	check.eq("air", self:Become("air"), self)
	self:Sleep(0.1)
	check.eq("flies", self.layer, "air")
	check.ok("with another weapon", first.name ~= "ARM_LIGHTCANNON", first.name)
	check.ok("to the same target", self.order and self.order.unit == target, self.order and self.order.kind)
	check.ok("and shoots at it", fires(self, 7))
	check.eq("back", self:Become("quick"), self)
	self:Sleep(1.5)
	check.eq("on the ground", self.layer, "ground")
	check.eq("with the weapon it began with", first.name, "ARM_LIGHTCANNON")
	check.eq("alone", second.name, nil)
	check.ok("the attack goes on there", self.order and self.order.unit == target, self.order and self.order.kind)
	check.done()
end
return script
