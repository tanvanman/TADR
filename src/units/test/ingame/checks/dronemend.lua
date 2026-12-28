-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=600 IsAirBase=1 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=300 BuildCostEnergy=100 BuildCostMetal=60
-- seconds: 80
-- expect: ^note 
-- Repair pads: hurt drones wait in line for the one pad and are mended there one after the other; a
-- reclaim that is taken back is mended too, and one that goes on gives the drone's metal back.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500 }
script.hardpoints = {
	turret1 = DOCK, turret2 = DOCK,
	boom1 = { holds = "drone", takes = { "@BIRD@" }, range = 500, repairs = true },
	boom4 = { holds = "aircraft" },
}
local turret1, turret2, boom1, boom4 = Game.Pieces("turret1", "turret2", "boom1", "boom4")
local repaired, done = {}, 0

function script:UnitFinished() done = done + 1 end
function script:UnitRepaired(drone, hardpoint) repaired[#repaired + 1] = { drone, hardpoint } end

function script:Create()
	local x, z = self.x, self.z
	local one, two = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	self:WaitUntil(function() return done == 2 end, 20)
	check.eq("two drones", #Game.Units{ host = self, role = "drone" }, 2)

	-- a reclaim begun is the way to hurt one without an enemy
	local full = one.maxHealth
	for _, drone in ipairs{ one, two } do
		drone:Reclaim()
		self:WaitUntil(function() return drone.health and drone.health < full * 0.6 end, 10)
		check.eq("a reclaim is stopped", drone:Reclaim(false), true)
	end
	local left = one.health
	self:Sleep(1.5)
	check.eq("and goes no further", one.health, left)
	check.eq("a dock without repairs mends nothing", #repaired, 0)

	check.eq("the first asks for a pad", one:Repair(), true)
	check.eq("the second waits in line", two:Repair(), true)
	check.ok("both are mended", self:WaitUntil(function() return #repaired == 2 end, 40), #repaired)
	check.ok("the first first, on the pad for drones", repaired[1] and repaired[1][1] == one and repaired[1][2] == "boom1")
	check.ok("then the second, for which it made room", repaired[2] and repaired[2][1] == two and repaired[2][2] == "boom1")
	check.eq("whole again", two.health, two.maxHealth)
	check.eq("the pad for aircraft was never theirs", (self:UnitOn(boom4) == nil), true)
	local ok, why = two:Repair()
	check.eq("there is nothing to mend", why, "the drone is not damaged")

	-- the metal of one that is taken apart
	local before = self.owner.metal
	local cost = Game.UnitInfo("@BIRD@").metal
	local stored, start = before.stored, Game.time
	two:Reclaim()
	check.ok("it is taken apart", self:WaitUntil(function() return not two.health end, 15))
	local took = Game.time - start
	self:Sleep(0.5)
	local after = self.owner.metal
	Game.Log(("note %.1f s for %d metal, stored %.0f then %.0f of %.0f"):format(took, cost, stored, after.stored, after.storage))
	check.near("in the game's own time for a unit of its cost", took, cost * 320 / 600 / 30, 0.8)
	check.eq("one drone left", #Game.Units{ host = self, role = "drone" }, 1)
	check.done()
end
return script
