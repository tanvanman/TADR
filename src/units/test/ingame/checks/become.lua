-- carrier: ARMTHOVR
-- stimulus: load
-- seconds: 12
-- part: NEXT ARMTHOVR heir.lua MaxDamage=4000
-- part: BARE ARMTHOVR -
-- A unit of another type in this one's place: what it carries goes with it, piece by name, and the
-- new unit's script is told what the old one hands it.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local link = TA.Pieces("link")
local next = TA.UnitInfo("@NEXT@")         -- a type whose name comes after this one's

function script:Create()
	check.ok("a file reads the facts of a type after its own as it loads", next and next.health == 4000, next and next.health)
	check.eq("a unit that stands: its layer", self:Layer(), "ground")
	check.eq("it does not fly", self:Flying(), false)
end

function script:Pickup(passenger)
	if self.took then return end
	self.took = passenger
	self:SetBusy(true)
	self:Attach(passenger, link)
	self:SetBusy(false)
	TA.Sleep(1)
	local unit, why = self:Become("NOSUCHUNIT")
	check.ok("a type the game has not", unit == nil and why == "there is no such unit type", why)
	unit, why = self:Become("@BARE@")
	check.ok("a type with no Lua script cannot take what the unit carries", unit == nil and tostring(why):find("runs no Lua script", 1, true), why)
	check.fails("the type is a name", nil, self.Become, self, {})
	check.fails("it hands on up to 8 values", "up to 8 values", self.Become, self, "@NEXT@", 1, 2, 3, 4, 5, 6, 7, 8, 9)
	local x, _, z = self:Position()
	local me = TA.Unit(self.id)
	check.ok("the unit is whole", me.health == me.maxHealth, me.health)
	unit, why = self:Become("@NEXT@", "cargo", passenger, self:Heading(), x, z)
	check.ok("Become gives the unit that took the place", unit ~= nil and unit.name == "@NEXT@" and unit.id ~= self.id, why)
	local again, twice = self:Become("@NEXT@")
	check.ok("once", again == nil and twice == "another unit has taken its place already", twice)
	check.eq("it carries nothing any more", #self:Carried(), 0)
	TA.Sleep(0.5)
	check.ok("the unit that was replaced runs no further", false)
end

return script
