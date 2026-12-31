-- stimulus: hit
-- seconds: 18
-- A unit under fire: the game tells it its health after each hit.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:Damaged(health)
	self.hits = (self.hits or 0) + 1
	if self.hits == 1 then
		check.ok("Damaged gets the health that is left, in points", type(health) == "number" and health > 0 and health < self.maxHealth, health)
		check.near("which is what self.health reads", health, self.health, self.maxHealth * 0.011)
		self.first = health
	elseif self.hits == 4 then
		check.ok("and it falls with the hits", health < self.first, health)
		check.done()
	end
end
