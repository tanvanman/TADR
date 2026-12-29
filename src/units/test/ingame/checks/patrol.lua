-- carrier: ARMFAV
-- stimulus: room
-- then: move 120 0
-- seconds: 20
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- part: BIG ARMFAV none MaxDamage=2000 MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- A patrol of the script's own goes round its points alone. Halt ends all of it, also after a change
-- of form, and leaves a move the player orders in its place.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { small = { unit = "@SELF@" }, big = { unit = "@BIG@" } }

local function doing(self) return self.order and self.order.kind or "nothing" end

function script:Create()
	self:Sleep(0.1)
	local x, z = self.x, self.z
	local home = { x = x, z = z }
	-- the unit stands on none of the points: the game adds no point there
	local round = { { x, z + 60 }, { x + 60, z + 60 }, { x, z + 60 } }      -- the first point again: a loop
	check.eq("a patrol", self:Patrol(round), true)
	self:Sleep(0.2)
	check.eq("it is on it", doing(self), "Patrolling")
	check.ok("it gets to the second point", self:WaitUntil(function() return self.x > x + 40 end, 4), self.x - x)
	local least = self.z - z
	check.ok("and back to the first", self:WaitUntil(function() least = math.min(least, self.z - z) return self.x < x + 20 end, 4), self.x - x)
	check.ok("not by where it began", least > 20, least)
	check.eq("another form", self:Become("big"), self)
	self:Sleep(0.5)
	check.eq("it is on it still", doing(self), "Patrolling")
	check.eq("Halt", self:Halt(), true)
	self:Sleep(0.2)
	check.ok("Halt ends it", doing(self) ~= "Patrolling", doing(self))
	self:Become("small")            -- as abtest.py knows it
	self:Sleep(0.5)
	x, z = self.x, self.z
	check.eq("a patrol again", self:Patrol({ { x, z + 60 }, { x, z } }), true)
	-- abtest.py orders the unit away, as the player does
	check.ok("the player's order takes its place", self:WaitUntil(function() return doing(self) == "Moving" end, 14), doing(self))
	check.eq("Halt then", self:Halt(), true)
	self:Sleep(0.2)
	check.eq("leaves the player's order", doing(self), "Moving")
	check.ok("which the unit carries out", self:WaitUntil(function() return math.abs(self.x - home.x - 120) < 24 and math.abs(self.z - home.z) < 24 end, 5),
		("%d, %d from there"):format(self.x - home.x - 120, self.z - home.z))
	check.done()
end

return script
