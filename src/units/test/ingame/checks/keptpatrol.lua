-- carrier: ARMFAV
-- stimulus: room
-- seconds: 3
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- loaded: 3 a patrol of the script's own is still its own
-- A script's patrol in a saved game. Halt ends a patrol the script gave, and leaves one the player
-- gave: which of the two it is must be known in the game loaded from the save too.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

local function patrolling(self)
	local order = self.order
	return order and order.kind == "Patrolling"
end

function script:Create()
	self:Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	local x, z = self.x, self.z
	check.eq("a patrol", self:Patrol({ { x, z + 60 }, { x + 60, z + 60 } }), true)
	self:Sleep(1)
	check.ok("it is on it", patrolling(self))
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.5)
		check.ok("it is on it in the loaded game", patrolling(self))
		check.eq("Halt", self:Halt(), true)
		self:Sleep(0.5)
		check.ok("Halt ends it", not patrolling(self))
		check.done()
	end)
end

return script
