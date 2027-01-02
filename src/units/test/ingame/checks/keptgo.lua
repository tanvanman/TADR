-- carrier: ARMFAV
-- stimulus: room
-- seconds: 4
-- set: MaxVelocity=0.05 Acceleration=0.05 BrakeRate=0.05
-- loaded: 3 what GoTo began goes on, and Halt still ends it
-- A script's own move in a saved game: a unit that crawls is on its way as the game is saved.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:Create()
	self:Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	local x, z = self.x, self.z
	check.eq("GoTo", self:GoTo(x + 200, z), true)
	self:Sleep(1)
	local order = self.order
	self.kind, self.toX = order and order.kind, order and order.x
	check.near("is the unit's order", self.toX, x + 200, 1)
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.5)
		local order = self.order
		check.ok("the unit is still on its way", order and order.kind == self.kind and order.x == self.toX, order and order.kind)
		check.eq("Halt", self:Halt(), true)
		self:Sleep(0.5)
		order = self.order
		check.ok("takes the order away", not order or order.kind ~= self.kind, order and order.kind)
		check.done()
	end)
end
