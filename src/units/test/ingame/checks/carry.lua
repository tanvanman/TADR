-- carrier: ARMTHOVR
-- stimulus: load
-- then: unload 0 -120
-- seconds: 16
-- Carrying: the game says which unit to take and which to set down; the script puts it on a piece.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local base2, link = TA.Pieces("base2", "link")

function script:Create()
	check.eq("a unit carries nothing at first", #self:Carried(), 0)
end

function script:Pickup(passenger)
	if self.took then return end
	self.took = passenger
	check.ok("Pickup gets a unit, which says what it is", tostring(passenger):match("^unit %d+$"), tostring(passenger))
	check.ok("and has its number in the game", type(passenger.id) == "number" and passenger.id > 0, passenger.id)
	check.fails("a number is not a unit", "a unit is expected", self.Attach, self, passenger.id, link)
	check.fails("a text is not a piece", nil, self.Attach, self, passenger, "link")
	self:SetBusy(true)
	local made, why = self:Attach(passenger, link)
	check.ok("Attach takes the unit the game offered", made == true, why)
	local carried = self:Carried()
	check.eq("Carried has one unit now", #carried, 1)
	check.ok("the one that was taken", carried[1] == passenger and carried[1].id == passenger.id)
	check.ok("Attach again, out of sight, of a unit it carries", self:Attach(passenger, link, true) == true)
	check.eq("still one", #self:Carried(), 1)
	self:Attach(passenger, link)
	self:SetBusy(false)
end

function script:Drop(passenger)
	if self.dropped then return end
	self.dropped = true
	check.ok("Drop gets the unit that was taken", passenger == self.took, tostring(passenger))
	check.ok("which is still carried", #self:Carried() == 1)
	self:SetBusy(true)
	local made, why = self:Detach(passenger)
	check.ok("a unit is not set down on the transport itself", made == false and why == "the ground under it is not free", why)
	check.eq("and is still carried", #self:Carried(), 1)
	self:Move(link, "x", 24)                -- held out to the side, over free ground
	TA.Sleep(0.2)
	made, why = self:Detach(passenger)
	check.ok("held out over free ground, Detach sets it down", made == true, why)
	self:Move(link, "x", 0)
	self:SetBusy(false)
	check.eq("Carried is empty again", #self:Carried(), 0)
	made, why = self:Detach(passenger)
	check.ok("a unit that is not carried is not set down", made == false and why == "this unit does not carry it", why)
	made, why = self:Attach(passenger, link)
	check.ok("nor taken back: the game offers a unit, the script does not pick one", made == false and why == "the game has not given this unit to carry", why)
	check.eq("and nothing is carried", #self:Carried(), 0)
	check.done()
end
