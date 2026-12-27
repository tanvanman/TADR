-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=600 IsAirBase=1 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=300 BuildCostEnergy=100 BuildCostMetal=60
-- seconds: 80
-- expect: ^note 
-- Repair pads: hurt drones wait in line for the one pad and are mended there one after the other; a
-- reclaim that is taken back is mended too, and one that goes on gives the drone's metal back.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 500 }
script.repairPads = { boom1 = "drones", boom4 = "aircraft" }
local turret1, turret2, boom1, boom4 = TA.Pieces("turret1", "turret2", "boom1", "boom4")
local repaired, done = {}, 0

function script:BuildDone() done = done + 1 end
function script:DroneRepaired(drone, piece) repaired[#repaired + 1] = { drone, piece } end

function script:Create()
	local x, _, z = self:Position()
	local one, two = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	TA.WaitUntil(function() return done == 2 end, 20)
	one, two = one.unit, two.unit
	check.eq("two drones", #self:Drones(), 2)

	-- a reclaim begun is the way to hurt one without an enemy
	local full = one.maxHealth
	for _, drone in ipairs{ one, two } do
		drone:Reclaim()
		TA.WaitUntil(function() return drone.health and drone.health < full * 0.6 end, 10)
		check.eq("a reclaim is stopped", drone:Reclaim(false), true)
	end
	local left = one.health
	TA.Sleep(1.5)
	check.eq("and goes no further", one.health, left)
	check.eq("a piece that is no pad mends nothing", #repaired, 0)

	check.eq("the first asks for a pad", one:Repair(), true)
	check.eq("the second waits in line", two:Repair(), true)
	check.ok("both are mended", TA.WaitUntil(function() return #repaired == 2 end, 40), #repaired)
	check.ok("the first first, on the pad for drones", repaired[1] and repaired[1][1] == one and repaired[1][2] == boom1)
	check.ok("then the second, for which it made room", repaired[2] and repaired[2][1] == two and repaired[2][2] == boom1)
	check.eq("whole again", two.health, two.maxHealth)
	check.eq("the pad for aircraft was never theirs", self:PieceFree(boom4), true)
	local ok, why = two:Repair()
	check.eq("there is nothing to mend", why, "the drone is not damaged")

	-- the metal of one that is taken apart
	local before = self:Player().metal
	local cost = TA.UnitInfo("@BIRD@").metal
	local stored, start = before.stored, TA.GameTime()
	two:Reclaim()
	check.ok("it is taken apart", TA.WaitUntil(function() return not two.health end, 15))
	local took = TA.GameTime() - start
	TA.Sleep(0.5)
	local after = self:Player().metal
	TA.Log(("note %.1f s for %d metal, stored %.0f then %.0f of %.0f"):format(took, cost, stored, after.stored, after.storage))
	check.near("in the game's own time for a unit of its cost", took, cost * 320 / 600 / 30, 0.8)
	check.eq("one drone left", #self:Drones(), 1)
	check.done()
end
return script
