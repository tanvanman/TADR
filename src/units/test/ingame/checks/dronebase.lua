-- carrier: ARMASP
-- stimulus: room
-- reach: 900
-- set: Builder=1 WorkerTime=150 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=600 BuildCostEnergy=100 BuildCostMetal=60
-- seconds: 50
-- A hurt drone and an air base. The engine sends an aircraft under 3/4 of its health from its patrol
-- to any pad of its player, and CanCallIn one with nothing to do. A drone goes where its mothership says.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { base = { holds = "drone", takes = { "@BIRD@" }, range = 400 }, landpad = { holds = "aircraft" } }
local called = 0

function script:CanCallIn(aircraft)
	if aircraft.name == "@BIRD@" then called = called + 1 end
	return false
end

function script:Create()
	local bird, why = self:Build("@BIRD@", "base")
	check.ok("a drone in its dock, beside the pad", bird, why)
	if not bird then return check.done() end
	self:WaitUntil(function() return #check.builds(self) == 0 end, 20)
	bird:Reclaim()
	self:WaitUntil(function() return bird.health and bird.health < bird.maxHealth / 2 end, 10)
	check.eq("half taken apart", bird:Reclaim(false), true)
	local x, z = self.x, self.z
	check.eq("it goes on a patrol", bird:Patrol({ { x - 200, z - 60 }, { x + 200, z - 60 } }), true)
	local home = false
	for _ = 1, 100 do self:Sleep(0.1) home = home or bird.layer == "carried" end
	check.eq("it lands on no pad", home, false)
	check.eq("Halt", bird:Halt(), true)
	self:Sleep(4)
	check.eq("with nothing to do it is not called in", called, 0)
	check.done()
end
return script
