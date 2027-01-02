-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- reach: 900
-- set: Builder=1 WorkerTime=30000 MaxDamage=9000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@ @NEST@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100 MaxDamage=32000
-- part: NEST ARMTHOVR nestdie.lua Builder=1 WorkerTime=30000 BuildTime=3000 BuildCostEnergy=100 MaxDamage=300 ExplodeAs=SMALL_UNITEX canguard=1 FireStandOrders=1 StandingFireOrder=0
-- then: shoot @NEST@
-- seconds: 45
-- What becomes of the drones of a mothership that is destroyed: as the script says nothing else, the one that is out dies too.
-- One aboard dies with her either way. They have more health than one hit of 30000 takes. All hold their fire: the drones would shoot the tower first.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "build" } }
local turret1 = Game.Pieces("turret1")

local function birds(self) return Game.Units{ name = "@BIRD@", near = self, within = 700 } end

-- On the tower's side, so that its shots do not end in this unit.
function script:UnitFinished(nest)
	local x, z = self.x, self.z
	self:Detach(nest, x + 76, z - 44)
end

function script:Create()
	local nest, why = self:Build("@NEST@", turret1)
	check.ok("she is begun", nest, why)
	self:WaitUntil(function() return #check.builds(self) == 0 end, 10)
	check.ok("and set down", self:WaitUntil(function() return #Game.Units{ host = self } == 0 end, 2))
	check.ok("she has two drones", self:WaitUntil(function() return #birds(self) == 2 end, 10), #birds(self))
	check.eq("which are not this unit's", #Game.Units{ host = self, role = "drone" }, 0)
	check.ok("she is destroyed", self:WaitUntil(function() return not nest.health end, 30))
	self:Sleep(3)
	check.eq("drones left", #birds(self), 0)
	check.done()
end
return script
