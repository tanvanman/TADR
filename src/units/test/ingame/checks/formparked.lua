-- carrier: ARMBRAWL
-- stimulus: attack
-- reach: 500
-- seconds: 14
-- set: cruisealt=60
-- part: TANK ARMSTUMP none Objectname=ARMBRAWL Weapon1=ARM_LIGHTCANNON SightDistance=500
-- script.forms: an aircraft on the ground, told to attack, becomes a tank before it has lifted off. The
-- tank has a tank's attack order: it drives into range and shoots.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{ weapons = { {} } }
local base = Game.Pieces("base")
script.forms = { air = { unit = "@SELF@" }, tank = { unit = "@TANK@" } }
local shots = 0
function script:Aim() return true end
function script:Fire() shots = shots + 1 end
function script:FireFrom() return base end
function script:AimFrom() return base end

function script:Create()
	check.eq("it is parked", self.layer, "ground")
	check.ok("ordered to attack", self:WaitUntil(function() return self.order and self.order.unit end, 5))
	local target = self.order and self.order.unit
	check.eq("still on the ground", self.layer, "ground")
	check.eq("a tank", self:Become("tank"), self)
	self:Sleep(0.2)
	check.eq("is the other unit", self.name, "@TANK@")
	check.ok("on the same target", self.order and self.order.unit == target, self.order and self.order.kind)
	check.ok("and shoots at it", self:WaitUntil(function() return shots > 1 end, 7), shots)
	check.eq("from the ground", self.layer, "ground")
	check.done()
end
return script
