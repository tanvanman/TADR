-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- reach: 900
-- set: Builder=1 WorkerTime=30000 MaxDamage=9000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100 MaxDamage=120
-- then: shoot @BIRD@
-- seconds: 45
-- A drone that is shot down: its mothership is told, also when she builds the next in the same moment.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }
local turret1, turret2 = Game.Pieces("turret1", "turret2")
local lost, done = {}, 0
function script:UnitFinished() done = done + 1 end
function script:UnitLost(drone, hardpoint) lost[#lost + 1] = { drone, drone.name, hardpoint } end

function script:Create()
	local bird = self:Build("@BIRD@", turret1)
	self:WaitUntil(function() return done == 1 end, 10)
	local x, z = self.x, self.z
	check.eq("out it goes", bird:Patrol({ { x + 60, z - 60 }, { x + 90, z - 30 } }), true)
	check.ok("it is shot down", self:WaitUntil(function() return not bird.health end, 30), bird.health)
	local number = bird.id
	local again, why = self:Build("@BIRD@", turret1)            -- at once: it may get the lost one's number
	check.ok("its piece is free for the next", again, why)
	self:Sleep(0.3)
	check.ok("UnitLost names it, its type and its hardpoint", #lost == 1 and lost[1][1].id == number and lost[1][2] == "@BIRD@" and lost[1][3] == "turret1", #lost)
	check.ok("and says it is gone", lost[1] and lost[1][1].health == nil, lost[1] and lost[1][1].health)
	self:WaitUntil(function() return done == 2 end, 10)
	check.eq("which is hers", #Game.Units{ host = self, role = "drone" }, 1)
	check.done()
end
return script
