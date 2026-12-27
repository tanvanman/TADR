-- carrier: ARMTHOVR
-- stimulus: foes
-- reach: 900
-- set: Builder=1 WorkerTime=30000 canguard=1
-- builds: @BIRD@ ARMFAV
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 75
-- expect: ^note 
-- A mothership and one flying drone: built on a piece and kept there, sent out, sent home, sent to
-- fight and to guard, mended on a pad and taken apart; and every reason an order is refused for.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 420 }
script.repairPads = { turret2 = "drones" }
local turret1, turret2 = TA.Pieces("turret1", "turret2")
local idle, docked, lost, repaired = {}, {}, {}, {}
local done

function script:BuildDone(job) done = job.unit end

function script:DroneIdle(drone) idle[#idle + 1] = drone end
function script:DroneDocked(drone, piece) docked[#docked + 1] = { drone, piece } end
function script:DroneLost(drone, name) lost[#lost + 1] = name end
function script:DroneRepaired(drone, piece) repaired[#repaired + 1] = { drone, piece } end

local function far(a, b)
	local ax, _, az = a:Position()
	local bx, _, bz = b:Position()
	return ax and bx and math.sqrt((ax - bx) ^ 2 + (az - bz) ^ 2) or 9999
end
local function to(unit, x, z)
	local ux, _, uz = unit:Position()
	return ux and math.sqrt((ux - x) ^ 2 + (uz - z) ^ 2) or 9999
end

function script:Create()
	local x, _, z = self:Position()
	local me = TA.Unit(self.id)
	check.eq("no drones yet", #self:Drones(), 0)
	local job, why = self:Build("@BIRD@", turret1)
	check.ok("the drone is begun", job, why)
	if not job then return check.done() end
	local bird = job.unit
	check.eq("its frame counts", self:Drones()[1], bird)
	local ok, said = bird:GoTo(x + 100, z)
	check.eq("a frame takes no order", said, "the drone is not finished")
	check.ok("it is finished", TA.WaitUntil(function() return done == bird end, 8))
	TA.Sleep(1)
	check.eq("a new one is not told as docked", #docked, 0)
	check.eq("it stays on the mothership", bird:Layer(), "carried")
	check.eq("Drones by name", #self:Drones("@BIRD@"), 1)
	check.eq("and by another", #self:Drones("ARMFAV"), 0)

	-- refusals
	ok, said = bird:GoTo(x + 600, z)
	check.eq("a point too far", said, "out of the drones' range")
	ok, said = me:GoTo(x, z)
	check.eq("no drone of its own", said, "the unit is not a drone of this unit")
	ok, said = bird:Repair()
	check.eq("a whole drone", said, "the drone is not damaged")
	check.fails("no arguments", "number expected", function() bird:GoTo() end)
	check.fails("a patrol of nothing", "1 to 16", function() bird:Patrol({}) end)

	-- out and home
	ok, said = bird:GoTo(x - 200, z)
	check.ok("GoTo launches it", ok, said)
	check.ok("it gets there", TA.WaitUntil(function() return to(bird, x - 200, z) < 60 end, 12), to(bird, x - 200, z))
	check.ok("DroneIdle", TA.WaitUntil(function() return idle[1] == bird end, 6))
	check.eq("it is in the air", bird:Layer(), "air")
	ok, said = bird:Reclaim()
	check.eq("out there it is not taken apart", said, "the drone is not docked")
	ok, said = bird:Dock(turret2)
	check.ok("Dock", ok, said)
	local other, taken = self:Build("ARMFAV", turret2)
	check.eq("its piece is kept for it", taken, "the piece is taken")
	check.ok("it docks", TA.WaitUntil(function() return #docked > 0 end, 15), far(bird, me))
	check.ok("on the piece it was told", docked[1] and docked[1][1] == bird and docked[1][2] == turret2)
	check.eq("and is carried", bird:Layer(), "carried")

	-- a fight
	local foes = self:Enemies(400)
	check.ok("there are enemies", #foes > 0, #foes)
	local foe = foes[1]
	if foe then
		local health = foe.health
		ok, said = bird:Guard(foe)
		check.eq("an enemy is not guarded", said, "it is an enemy")
		ok, said = bird:Attack(foe)
		check.ok("Attack", ok, said)
		check.ok("it is hurt", TA.WaitUntil(function() return not foe.health or foe.health < health end, 15), foe.health)
		local o = bird:Order()
		check.ok("Order tells the attack", o and o.unit == foe or not foe.health, o and o.kind)
	end
	ok, said = bird:Guard(me)
	check.ok("Guard", ok, said)
	TA.Sleep(3)
	check.ok("it stays by her", far(bird, me) < 420, far(bird, me))
	ok, said = bird:Patrol({ { x - 150, z - 100 }, { x + 150, z - 100 } })
	check.ok("Patrol", ok, said)
	local west, east = false, false
	TA.WaitUntil(function()
		local bx = bird:Position()
		west, east = west or bx and bx < x - 90, east or bx and bx > x + 90
		return west and east
	end, 20)
	check.ok("it goes to both ends", west and east, tostring(west) .. " " .. tostring(east))
	check.eq("Halt", bird:Halt(), true)

	-- mended, then taken apart
	bird:Dock(turret1)
	TA.WaitUntil(function() return #docked > 1 end, 15)
	check.eq("it is home", bird:Layer(), "carried")
	TA.Log("note " .. tostring(bird.health) .. " of " .. tostring(bird.maxHealth))
	local start = TA.GameTime()
	ok, said = bird:Reclaim()
	check.ok("Reclaim", ok, said)
	check.ok("it is gone", TA.WaitUntil(function() return #self:Drones() == 0 end, 10), bird.health)
	TA.Log("note reclaimed in " .. (TA.GameTime() - start))
	check.eq("which is no loss", #lost, 0)
	check.done()
end
return script
