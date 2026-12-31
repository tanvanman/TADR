-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=600 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=300 BuildCostEnergy=100 BuildCostMetal=60
-- part: NEXT ARMTHOVR nestheir.lua Builder=1 WorkerTime=600 FireStandOrders=1 StandingFireOrder=0
-- seconds: 40
-- Another unit takes the mothership's place from inside NanoFrom, which the game asks while it goes
-- through her drones: the drones are all the new one's, and the one that was taken apart is whole still.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK, boom1 = DOCK }
local turret1, turret2, boom1 = Game.Pieces("turret1", "turret2", "boom1")
local link = Game.Pieces("link")
local done = 0

function script:UnitFinished() done = done + 1 end

function script:NanoFrom()
	if self.change then
		self.change = false
		local unit, why = self:Become("@NEXT@", #Game.Units{ host = self })
		check.ok("Become in NanoFrom", unit, why)
		for i = 1, 2000 do self[i] = { i, i, i, i, i, i, i, i } end       -- memory that has just been given back is used again
	end
	return link
end

function script:Create()
	for _, at in ipairs{ turret1, turret2, boom1 } do
		local drone, why = self:Build("@BIRD@", at)
		check.ok("a drone", drone, why)
	end
	self:WaitUntil(function() return done == 3 end, 25)
	local first = self:UnitOn(turret1)
	check.eq("Reclaim", first and first:Reclaim(), true)
	self.change = true
end

return script
