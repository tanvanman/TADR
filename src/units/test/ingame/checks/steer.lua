-- carrier: ARMFAV
-- stimulus: room
-- seconds: 16
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- expect: Steer gives a heading in degrees and a speed
-- script:Steer: the game asks where the unit heads and how fast, every tick it moves on the ground.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local TICK = 1 / 30

local function speed(self)
	local x, _, z = self:Velocity()
	return math.sqrt(x * x + z * z)
end

function script:Steer(goal)
	self.asked = (self.asked or 0) + 1
	self.goal = goal
	if self.mode == "slow" then return nil, 15 end
	if self.mode == "east" then return 90 end
	if self.mode == "bad" then return "north", {} end
end

function script:Create()
	local x0, _, z0 = self:Position()
	TA.Sleep(0.5)
	check.eq("a unit that stands is not steered", self.asked, nil)
	self:GoTo(x0 + 225, z0)
	TA.Sleep(1)
	local goal = self.goal
	check.ok("Steer is asked while the unit moves", (self.asked or 0) >= 20, self.asked)
	check.ok("the goal: the point it heads for", goal and math.abs(goal.z - z0) < 24 and goal.x > x0 and goal.x <= x0 + 240,
		goal and goal.x .. " " .. goal.z)
	check.turned("the heading the game would take: along its way", goal and goal.heading, 90, 25)
	check.near("the speed it has", goal and goal.speed, 45, 1.5)
	check.eq("whether it is the last point of the way", goal and type(goal.last), "boolean")
	self.mode = "slow"
	TA.Sleep(0.6)
	check.near("the speed the script answers", speed(self), 15, 1)
	self.mode = nil
	TA.Sleep(0.6)
	check.near("nothing: the game's own", speed(self), 45, 1.5)
	self:Halt()
	TA.Sleep(1)

	-- sent up the map and steered to its right edge: it runs to the right
	local x1, _, z1 = self:Position()
	self.mode = "east"
	self:GoTo(x1, z1 - 120)
	TA.Sleep(1.5)
	local x2, _, z2 = self:Position()
	check.ok("the heading the script answers", x2 - x1 > 30 and math.abs(z2 - z1) < 12, (x2 - x1) .. " " .. (z2 - z1))
	check.turned("the unit faces it", self:Heading(), 90, 3)
	self.mode = "bad"
	TA.Sleep(0.3)
	self.mode = nil
	self:Halt()
	check.done()
end

return script
