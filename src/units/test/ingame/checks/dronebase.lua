-- carrier: ARMASP
-- stimulus: room
-- reach: 900
-- set: Builder=1 WorkerTime=150 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=600 BuildCostEnergy=100 BuildCostMetal=60
-- seconds: 50
-- A hurt drone and an air base. The engine sends an aircraft under 3/4 of its health from its patrol
-- to any pad of its player, and CallIn one with nothing to do. A drone goes where its mothership says.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 400 }
local landpad = TA.Pieces("landpad")
local asked, called = 0, 0

function script:LandingPads() asked = asked + 1 return { landpad } end
function script:CallIn(aircraft)
	if aircraft.name == "@BIRD@" then called = called + 1 end
	return false
end

function script:Create()
	local job, why = self:Build("@BIRD@", landpad)
	if not check.ok("a drone on the pad", job, why) and not job then return check.done() end
	local bird = job.unit
	TA.WaitUntil(function() return #self:Jobs() == 0 end, 20)
	bird:Reclaim()
	TA.WaitUntil(function() return bird.health and bird.health < bird.maxHealth / 2 end, 10)
	check.eq("half taken apart", bird:Reclaim(false), true)
	local x, _, z = self:Position()
	asked = 0
	check.eq("it goes on a patrol", bird:Patrol({ { x - 200, z - 60 }, { x + 200, z - 60 } }), true)
	local home = false
	for _ = 1, 100 do TA.Sleep(0.1) home = home or bird:Layer() == "carried" end
	check.eq("no pad is asked for it", asked, 0)
	check.eq("and it lands on none", home, false)
	check.eq("Halt", bird:Halt(), true)
	TA.Sleep(4)
	check.eq("with nothing to do it is not called in", called, 0)
	check.done()
end
return script
