-- carrier: ARMTHOVR
-- stimulus: load
-- then: unload 0 -120
-- seconds: 18
-- part: AIRC ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=80
-- script.forms with a passenger aboard: it flies up and comes down with the unit, and is set down after.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { hover = { unit = "@SELF@", seconds = 0.5 }, air = { unit = "@AIRC@", seconds = 0.5 } }
local link = Game.Pieces("link")

local function aboard(self, when)
	check.ok(when .. ": the passenger is aboard", self:UnitOn(link) == self.took and self.took.host == self)
	check.near(when .. ": and where the unit is", self.took.y, self.y, 40)
end

function script:Pickup(passenger)
	if self.took then return end
	self.took = passenger
	self:Attach(passenger, link)
	self:Start(function(self)
		self:Sleep(0.5)
		check.eq("air", self:Become("air"), self)
		self:Sleep(2)
		check.eq("it flies", self.layer, "air")
		aboard(self, "in the air")
		check.eq("hover", self:Become("hover"), self)
		self:Sleep(1)
		check.eq("it is down", self.layer, "ground")
		aboard(self, "down again")
	end)
end

function script:Drop(passenger)
	if self.dropped then return end
	self.dropped = true
	local made, why = self:Detach(passenger, self.x + 72, self.z)       -- beside the unit's own squares, whichever way it faces
	check.ok("the order to unload sets it down", made == true, why)
	check.done()
end
return script
