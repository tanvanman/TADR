-- What takes the place of checks/become.lua's unit.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local link = Game.Pieces("link")

function script:Create()
	local unit, why = self:Become("@NEXT@")     -- while the unit it is put in the place of is still in its own Become
	check.ok("a unit being made in another's place becomes no third", not unit and why == "a unit is being made in another's place just now", why)
end

function script:Became(old, word, passenger, heading, x, z)
	check.ok("Became gets the unit it replaced", tostring(old):match("^unit %d+$") and old.id ~= self.id, tostring(old))
	check.eq("and what that unit handed on", word, "cargo")
	local carried = Game.Units{ host = self }
	check.ok("it carries what the old unit carried", #carried == 1 and carried[1] == passenger, #carried)
	check.ok("on the piece of the same name", self:UnitOn(link) == passenger and passenger.hardpoint == "link", tostring(passenger.hardpoint))
	local hx, hz = self.x, self.z
	check.near("it is where the old unit was: x", hx, x, 1)
	check.near("z", hz, z, 1)
	check.turned("and faces as it did", self.heading, heading, 1)
	local me = Game.Unit(self.id)
	check.ok("with its health in proportion", me.health == 4000 and me.maxHealth == 4000, me.health)
	self:Sleep(0.5)
	check.eq("the old unit is gone", Game.Unit(old.id), nil)
	self:Move(link, "x", 24)
	self:Sleep(0.2)
	local made, why = self:Detach(passenger)
	check.ok("and it sets down what it took over", made == true, why)
	check.eq("so that it carries nothing", #Game.Units{ host = self }, 0)
	check.done()
end

return script
