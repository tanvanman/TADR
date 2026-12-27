-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- reach: 400
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 40
-- A drone that has landed beside its mothership docks again: it has to take off first, though it is
-- near enough already to steer to the height of its piece.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 400 }
local turret1 = TA.Pieces("turret1")
local idle, docked = false, nil

function script:DroneIdle() idle = true end
function script:DroneDocked(drone, piece) docked = piece end

function script:Create()
	local bird = self:Build("@BIRD@", turret1).unit
	TA.WaitUntil(function() return #self:Jobs() == 0 end, 10)
	local x, _, z = self:Position()
	for _, far in ipairs{ 100, 160 } do
		idle, docked = false, nil
		check.eq("GoTo", bird:GoTo(x + far, z), true)
		check.ok("it arrives", TA.WaitUntil(function() return idle end, 10))
		check.ok("and lands", TA.WaitUntil(function() return bird:Layer() == "ground" end, 10), bird:Layer())
		check.eq("Dock", bird:Dock(turret1), true)
		check.ok("it takes off and docks", TA.WaitUntil(function() return docked == turret1 end, 10), bird:Layer())
	end
	check.done()
end
return script
