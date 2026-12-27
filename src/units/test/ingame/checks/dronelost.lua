-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- reach: 900
-- set: Builder=1 WorkerTime=30000 MaxDamage=9000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100 MaxDamage=120
-- then: shoot @BIRD@
-- seconds: 45
-- A drone that is shot down: its mothership is told, and builds the next.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 500 }
local turret1, turret2 = TA.Pieces("turret1", "turret2")
local lost, done = {}, 0
function script:BuildDone() done = done + 1 end
function script:DroneLost(drone, name) lost[#lost + 1] = { drone, name } end

function script:Create()
	local job = self:Build("@BIRD@", turret1)
	local bird = job.unit
	TA.WaitUntil(function() return done == 1 end, 10)
	local x, _, z = self:Position()
	check.eq("out it goes", bird:Patrol({ { x + 60, z - 60 }, { x + 90, z - 30 } }), true)
	check.ok("it is shot down", TA.WaitUntil(function() return not bird.health end, 30), bird.health)
	TA.Sleep(0.3)
	check.ok("DroneLost names it and its type", lost[1] and lost[1][1] == bird and lost[1][2] == "@BIRD@", #lost)
	check.eq("she has none left", #self:Drones(), 0)
	local again, why = self:Build("@BIRD@", turret1)
	check.ok("its piece is free for the next", again, why)
	TA.WaitUntil(function() return done == 2 end, 10)
	check.eq("which is hers", #self:Drones(), 1)
	check.done()
end
return script
