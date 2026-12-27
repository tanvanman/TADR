-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- reach: 900
-- set: Builder=1 WorkerTime=30000 MaxDamage=9000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@ @NEST@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100 MaxDamage=3000
-- part: NEST ARMTHOVR nestdie.lua Builder=1 WorkerTime=30000 BuildTime=3000 BuildCostEnergy=100 MaxDamage=300 ExplodeAs=SMALL_UNITEX canguard=1 FireStandOrders=1 StandingFireOrder=0
-- then: shoot @NEST@
-- seconds: 45
-- What becomes of the drones of a mothership that is destroyed: as the script says nothing else, the one that is out dies too.
-- One aboard dies with her either way. All hold their fire: the drones would shoot the tower first.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local turret1 = TA.Pieces("turret1")

local function birds(self) return self:Units({ name = "@BIRD@", near = 700 }) end

-- On the tower's side, so that its shots do not end in this unit.
function script:BuildDone(job)
	local x, _, z = self:Position()
	self:Release(job.unit, x + 76, z - 44)
end

function script:Create()
	local job, why = self:Build("@NEST@", turret1)
	check.ok("she is begun", job, why)
	local nest = job.unit
	TA.WaitUntil(function() return #self:Jobs() == 0 end, 10)
	check.ok("and set down", TA.WaitUntil(function() return #self:Carried() == 0 end, 2))
	check.ok("she has two drones", TA.WaitUntil(function() return #birds(self) == 2 end, 10), #birds(self))
	check.eq("which are not this unit's", #self:Drones(), 0)
	check.ok("she is destroyed", TA.WaitUntil(function() return not nest.health end, 30))
	TA.Sleep(3)
	check.eq("drones left", #birds(self), 0)
	check.done()
end
return script
