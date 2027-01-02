-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- reach: 400
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 40
-- A drone that has landed beside its mothership docks again: it has to take off first, though it is
-- near enough already to steer to the height of its piece.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 400 }
script.hardpoints = { turret1 = DOCK }
local turret1 = Game.Pieces("turret1")
local idle, docked = false, nil

function script:UnitIdle() idle = true end
function script:UnitArrived(drone, hardpoint) docked = hardpoint end

function script:Create()
	local bird = self:Build("@BIRD@", turret1)
	self:WaitUntil(function() return #check.builds(self) == 0 end, 10)
	local x, z = self.x, self.z
	for _, far in ipairs{ 100, 160 } do
		idle, docked = false, nil
		check.eq("GoTo", bird:GoTo(x + far, z), true)
		check.ok("it arrives", self:WaitUntil(function() return idle end, 10) and math.abs(bird.x - x - far) < 60, bird.x - x)
		check.ok("and lands", self:WaitUntil(function() return bird.layer == "ground" end, 10), bird.layer)
		check.eq("Dock", bird:Dock(turret1), true)
		check.ok("it takes off and docks", self:WaitUntil(function() return docked == "turret1" end, 10), bird.layer)
	end
	check.done()
end
return script
