-- carrier: ARMFAV
-- stimulus: room
-- then: move 120 0
-- seconds: 20
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- A patrol of the script's own, and a move the player orders in its place: Halt ends the first and
-- leaves the second.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

local function doing(self) return self.order and self.order.kind or "nothing" end

function script:Create()
	self:Sleep(0.1)
	local x, z = self.x, self.z
	check.eq("a patrol", self:Patrol({ { x, z + 60 }, { x, z } }), true)
	self:Sleep(0.2)
	check.eq("it is on it", doing(self), "Patrolling")
	check.eq("Halt", self:Halt(), true)
	self:Sleep(0.2)
	check.ok("Halt ends it", doing(self) ~= "Patrolling", doing(self))
	check.eq("a patrol again", self:Patrol({ { x, z + 60 }, { x, z } }), true)
	-- abtest.py orders the unit away, as the player does
	check.ok("the player's order takes its place", self:WaitUntil(function() return doing(self) == "Moving" end, 14), doing(self))
	check.eq("Halt then", self:Halt(), true)
	self:Sleep(0.2)
	check.eq("leaves the player's order", doing(self), "Moving")
	check.ok("which the unit carries out", self:WaitUntil(function() return math.abs(self.x - x - 120) < 24 and math.abs(self.z - z) < 24 end, 5),
		("%d, %d from there"):format(self.x - x - 120, self.z - z))
	check.done()
end

return script
