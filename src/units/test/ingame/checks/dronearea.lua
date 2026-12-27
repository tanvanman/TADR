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
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local RANGE = 260
script.drones = { "@BIRD@", range = RANGE }
local turret1, turret2 = TA.Pieces("turret1", "turret2")
local idle, docked, done = 0, 0, 0

function script:BuildDone() done = done + 1 end
function script:DroneIdle() idle = idle + 1 end
function script:DroneDocked() docked = docked + 1 end

local function far(self, unit)
	local ax, _, az = self:Position()
	local bx, _, bz = unit:Position()
	return bx and math.sqrt((ax - bx) ^ 2 + (az - bz) ^ 2) or 9999
end

function script:Create()
	local x, _, z = self:Position()
	local one, two = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	TA.WaitUntil(function() return done == 2 end, 10)
	one, two = one.unit, two.unit
	check.eq("both are drones", #self:Drones(), 2)

	-- to the edge of the area and back: never far past it
	local ok, why = one:Patrol({ { x, z + 20 }, { x + RANGE - 10, z } })
	check.ok("a patrol to the edge", ok, why)
	local most = 0
	for _ = 1, 150 do most = math.max(most, far(self, one)) TA.Sleep(0.1) end
	TA.Log("note at most " .. math.floor(most) .. " from her")
	check.ok("it stays in the area, give or take its own speed", most < RANGE * 1.25 and most > RANGE * 0.6, most)
	check.eq("a patrol has no end", idle, 0)

	-- she leaves: the one that guards her comes along, the one that patrols loses its points
	two:Guard(self)
	TA.Sleep(1)
	local gone = x + 700
	check.ok("she drives off", self:GoTo(gone, z))
	local out, worst = 0, 0
	TA.WaitUntil(function()
		local f = far(self, two)
		worst = math.max(worst, f)
		out = math.max(out, far(self, one))
		return math.abs((self:Position()) - gone) < 40
	end, 25)
	TA.Log("note the guard at most " .. math.floor(worst) .. ", the patrol " .. math.floor(out))
	check.ok("the one that guards her stays in the area", worst < RANGE * 1.4, worst)
	check.ok("so does the one whose patrol she left", out < RANGE * 1.4, out)
	check.ok("which has nothing left to do then", idle == 1, idle)
	ok, why = one:GoTo(x, z)
	check.eq("her old place is out of the area now", why, "out of the drones' range")

	-- docking on a mothership that drives
	self:GoTo(x, z)
	TA.Sleep(1)
	check.ok("Dock", one:Dock(turret1) and two:Dock(turret2))
	check.ok("both dock while she drives", TA.WaitUntil(function() return docked == 2 end, 20), docked)
	check.eq("and are aboard", #self:Carried(), 2)
	check.done()
end
return script
