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
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 420 },
	turret2 = { holds = "drone", takes = { "@BIRD@" }, range = 420, repairs = true },
}
local turret1, turret2 = Game.Pieces("turret1", "turret2")
local idle, docked, lost, repaired = {}, {}, {}, {}
local done

function script:UnitFinished(drone) done = drone end

function script:UnitIdle(drone) idle[#idle + 1] = drone end
function script:UnitArrived(drone, hardpoint) docked[#docked + 1] = { drone, hardpoint } end
function script:UnitLost(drone, hardpoint) lost[#lost + 1] = drone.name end
function script:UnitRepaired(drone, hardpoint) repaired[#repaired + 1] = { drone, hardpoint } end

local function far(a, b)
	local ax, az = a.x, a.z
	local bx, bz = b.x, b.z
	return ax and bx and math.sqrt((ax - bx) ^ 2 + (az - bz) ^ 2) or 9999
end
local function to(unit, x, z)
	local ux, uz = unit.x, unit.z
	return ux and math.sqrt((ux - x) ^ 2 + (uz - z) ^ 2) or 9999
end

function script:Create()
	local x, z = self.x, self.z
	local me = Game.Unit(self.id)
	check.eq("no drones yet", #Game.Units{ host = self, role = "drone" }, 0)
	local bird, why = self:Build("@BIRD@", turret1)
	check.ok("the drone is begun", bird, why)
	if not bird then return check.done() end
	check.eq("its frame counts", Game.Units{ host = self, role = "drone" }[1], bird)
	local ok, said = bird:GoTo(x + 100, z)
	check.eq("a frame takes no order", said, "the drone is not finished")
	check.ok("it is finished", self:WaitUntil(function() return done == bird end, 8))
	self:Sleep(1)
	check.eq("a new one is not told as docked", #docked, 0)
	check.eq("it stays on the mothership", bird.layer, "carried")
	check.eq("its drones by name", #Game.Units{ host = self, role = "drone", name = "@BIRD@" }, 1)
	check.eq("and by another", #Game.Units{ host = self, role = "drone", name = "ARMFAV" }, 0)

	-- refusals
	ok, said = bird:GoTo(x + 600, z)
	check.eq("a point too far", said, "out of the drones' range")
	ok, said = bird:Repair()
	check.eq("a whole drone", said, "the drone is not damaged")
	check.fails("no arguments", "number expected", function() bird:GoTo() end)
	check.fails("a patrol of nothing", "1 to 16", function() bird:Patrol({}) end)

	-- out and home
	ok, said = bird:GoTo(x - 200, z)
	check.ok("GoTo launches it", ok, said)
	check.ok("its velocity is there to read", self:WaitUntil(function() return bird.vx and bird.vx < -30 end, 5), bird.vx)
	local bx, bz, vx, vz = bird.x, bird.z, bird.vx, bird.vz
	self:Sleep(0.1)
	check.near("and is how it moves: x", (bird.x - bx) * 10, vx, 25)
	check.near("z", (bird.z - bz) * 10, vz, 25)
	check.ok("it gets there", self:WaitUntil(function() return to(bird, x - 200, z) < 60 end, 12), to(bird, x - 200, z))
	check.ok("UnitIdle", self:WaitUntil(function() return idle[1] == bird end, 6))
	check.eq("it is in the air", bird.layer, "air")
	ok, said = bird:Reclaim()
	check.eq("out there it is not taken apart", said, "the drone is not docked")
	ok, said = bird:Dock(turret2)
	check.ok("Dock", ok, said)
	local other, taken = self:Build("@BIRD@", turret2)
	check.eq("its piece is kept for it", taken, "the piece is taken")
	check.ok("it docks", self:WaitUntil(function() return #docked > 0 end, 15), far(bird, me))
	check.ok("on the piece it was told", docked[1] and docked[1][1] == bird and docked[1][2] == "turret2")
	check.eq("and is carried", bird.layer, "carried")

	-- a fight
	local foes = Game.Units{ owner = "enemy", near = self, within = 400 }
	check.ok("there are enemies", #foes > 0, #foes)
	local foe = foes[1]
	if foe then
		local health = foe.health
		ok, said = foe:GoTo(x, z)
		check.eq("an enemy takes no order", said, "the unit is not a drone of this unit")
		ok, said = bird:Guard(foe)
		check.eq("an enemy is not guarded", said, "it is an enemy")
		ok, said = bird:Attack(foe)
		check.ok("Attack", ok, said)
		check.ok("it is hurt", self:WaitUntil(function() return not foe.health or foe.health < health end, 15), foe.health)
		local o = bird.order
		check.ok("order tells the attack", o and o.unit == foe or not foe.health, o and o.kind)
	end
	ok, said = bird:Guard(me)
	check.ok("Guard", ok, said)
	self:Sleep(3)
	check.ok("it stays by her", far(bird, me) < 420, far(bird, me))
	ok, said = bird:Patrol({ { x - 150, z - 100 }, { x + 150, z - 100 } })
	check.ok("Patrol", ok, said)
	local west, east = false, false
	self:WaitUntil(function()
		local bx = bird.x
		west, east = west or bx and bx < x - 90, east or bx and bx > x + 90
		return west and east
	end, 20)
	check.ok("it goes to both ends", west and east, tostring(west) .. " " .. tostring(east))
	check.eq("Halt", bird:Halt(), true)

	-- mended, then taken apart
	bird:Dock(turret1)
	self:WaitUntil(function() return #docked > 1 end, 15)
	check.eq("it is home", bird.layer, "carried")
	Game.Log("note " .. tostring(bird.health) .. " of " .. tostring(bird.maxHealth))
	local start = Game.time
	ok, said = bird:Reclaim()
	check.ok("Reclaim", ok, said)
	check.ok("it is gone", self:WaitUntil(function() return #Game.Units{ host = self, role = "drone" } == 0 end, 10), bird.health)
	Game.Log("note reclaimed in " .. (Game.time - start))
	check.eq("which is no loss", #lost, 0)
	check.done()
end
return script
