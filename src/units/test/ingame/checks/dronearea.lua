-- carrier: ARMTHOVR
-- stimulus: room
-- reach: 900
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 80
-- expect: ^note 
-- The area of the drones: how far one goes past its edge, a mothership that leaves one behind, and
-- one that guards her while she drives.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local RANGE = 260
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = RANGE }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }
local turret1, turret2 = Game.Pieces("turret1", "turret2")
local idle, docked, done = 0, 0, 0

function script:UnitFinished() done = done + 1 end
function script:UnitIdle() idle = idle + 1 end
function script:UnitArrived() docked = docked + 1 end

local function far(self, unit)
	local ax, az = self.x, self.z
	local bx, bz = unit.x, unit.z
	return bx and math.sqrt((ax - bx) ^ 2 + (az - bz) ^ 2) or 9999
end

function script:Create()
	local x, z = self.x, self.z
	local one, two = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	self:WaitUntil(function() return done == 2 end, 10)
	check.eq("both are drones", #Game.Units{ host = self, role = "drone" }, 2)

	-- to the edge of the area and back: never far past it
	local ok, why = one:Patrol({ { x, z + 20 }, { x + RANGE - 10, z } })
	check.ok("a patrol to the edge", ok, why)
	local most = 0
	for _ = 1, 150 do most = math.max(most, far(self, one)) self:Sleep(0.1) end
	Game.Log("note at most " .. math.floor(most) .. " from her")
	check.ok("it stays in the area, give or take its own speed", most < RANGE * 1.25 and most > RANGE * 0.6, most)
	check.eq("a patrol has no end", idle, 0)

	-- she leaves: the one that guards her comes along, the one that patrols loses its points
	two:Guard(self)
	self:Sleep(1)
	local gone = x + 700
	check.ok("she drives off", self:GoTo(gone, z))
	local out, worst = 0, 0
	self:WaitUntil(function()
		local f = far(self, two)
		worst = math.max(worst, f)
		out = math.max(out, far(self, one))
		return math.abs(self.x - gone) < 40
	end, 25)
	Game.Log("note the guard at most " .. math.floor(worst) .. ", the patrol " .. math.floor(out))
	check.ok("the one that guards her stays in the area", worst < RANGE * 1.4, worst)
	check.ok("so does the one whose patrol she left", out < RANGE * 1.4, out)
	check.ok("which has nothing left to do then", idle == 1, idle)
	ok, why = one:GoTo(x, z)
	check.eq("her old place is out of the area now", why, "out of the drones' range")

	-- docking on a mothership that drives
	self:GoTo(x, z)
	self:Sleep(1)
	check.ok("Dock", one:Dock(turret1) and two:Dock(turret2))
	check.ok("both dock while she drives", self:WaitUntil(function() return docked == 2 end, 20), docked)
	check.ok("and are aboard", one.layer == "carried" and two.layer == "carried")
	check.done()
end
return script
