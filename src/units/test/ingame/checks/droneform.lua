-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL turnbird.lua BuildTime=3000 BuildCostEnergy=100
-- part: LOWB ARMBRAWL none cruisealt=40
-- seconds: 30
-- A drone changes to another of its forms on its way: it goes on to where it was sent, and its
-- mothership hears of it when it is there.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "@BIRD@", "@LOWB@" }, range = 700 } }
local turret1 = Game.Pieces("turret1")
local done = 0
function script:UnitFinished() done = done + 1 end
function script:UnitIdle(drone) self.idle = { drone.name, drone.x, drone.z } end

function script:Create()
	local bird = self:Build("@BIRD@", turret1)
	self:WaitUntil(function() return done == 1 end, 10)
	local x, z = self.x + 450, self.z
	check.eq("GoTo", bird:GoTo(x, z), true)
	check.ok("UnitIdle comes", self:WaitUntil(function() return self.idle end, 15))
	local idle = self.idle or {}
	check.eq("it has changed", idle[1], "@LOWB@")
	check.ok("and is there", idle[2] and math.abs(idle[2] - x) < 60 and math.abs(idle[3] - z) < 60, idle[2] and idle[2] - x)
	check.done()
end
return script
