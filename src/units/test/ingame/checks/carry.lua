-- carrier: ARMTHOVR
-- stimulus: load
-- then: unload 0 -120
-- seconds: 16
-- Carrying: the game says which unit to take and which to set down; the script puts it on a piece.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base2, link = Game.Pieces("base2", "link")

function script:Create()
	check.eq("a unit carries nothing at first", #Game.Units{ host = self }, 0)
end

function script:Pickup(passenger)
	if self.took then return end
	self.took = passenger
	check.ok("Pickup gets a unit, which says what it is", tostring(passenger):match("^unit %d+$"), tostring(passenger))
	check.ok("and has its number in the game", type(passenger.id) == "number" and passenger.id > 0, passenger.id)
	check.fails("a number is not a unit", "a unit is expected", self.Attach, self, passenger.id, link)
	check.fails("a text that names no piece is an error", "has no piece", self.Attach, self, passenger, "nosuch")
	self:SetBusy(true)
	local made, why = self:Attach(passenger, link)
	check.ok("Attach takes the unit the game offered", made == true, why)
	local carried = Game.Units{ host = self }
	check.eq("Game.Units{ host = self } has one unit now", #carried, 1)
	check.ok("the one that was taken", carried[1] == passenger and carried[1].id == passenger.id)
	check.ok("Attach again, out of sight, of a unit it carries", self:Attach(passenger, "hidden") == true)
	check.eq("still one", #Game.Units{ host = self }, 1)
	self:Attach(passenger, link)
	self:SetBusy(false)
end

function script:Drop(passenger)
	if self.dropped then return end
	self.dropped = true
	check.ok("Drop gets the unit that was taken", passenger == self.took, tostring(passenger))
	check.ok("which is still carried", #Game.Units{ host = self } == 1)
	self:SetBusy(true)
	local made, why = self:Detach(passenger)
	check.ok("a unit is not set down on the transport itself", made == false and why == "the ground under it is not free", why)
	check.eq("and is still carried", #Game.Units{ host = self }, 1)
	self:Move(link, "x", 36)                -- held out to the side, clear of its squares whichever way it faces
	self:Sleep(0.2)
	made, why = self:Detach(passenger)
	check.ok("held out over free ground, Detach sets it down", made == true, why)
	self:Move(link, "x", 0)
	self:SetBusy(false)
	check.eq("and is empty again", #Game.Units{ host = self }, 0)
	made, why = self:Detach(passenger)
	check.ok("a unit that is not carried is not set down", made == false and why == "this unit does not carry it", why)
	made, why = self:Attach(passenger)
	check.ok("with no piece named, it takes a hardpoint for passengers, and there is none", made == false and why == "no free hardpoint holds it as a passenger", why)
	made, why = self:Attach(passenger, "link")
	check.ok("a finished unit of the player nearby is taken with no order", made == true, why)
	check.ok("on the piece named by a text", self:UnitOn(link) == passenger and passenger.role == "passenger" and passenger.host == self)
	check.done()
end
