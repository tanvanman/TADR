-- carrier: ARMATLAS
-- set: canload=0 Builder=1 WorkerTime=600 FireStandOrders=1 StandingFireOrder=0 FootprintX=14 FootprintZ=14
-- builds: @CAR@
-- part: CAR ARMFAV - BuildTime=300 BuildCostEnergy=100 BuildCostMetal=60
-- seconds: 25
-- A ground drone of a very wide mothership (an aircraft: its size is the unit file's) is set down beside her, farther out than a script may
-- set a unit down (100 map pixels), and goes where it is told.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { link = { holds = "drone", takes = { "@CAR@" }, range = 400 } }
local link = Game.Pieces("link")

function script:UnitFinished(car)
	self:Start(function(self)
		check.eq("a script's own reach is as before", select(2, self:Detach(car, self.x + 130, self.z)), "the point is out of reach: over 100 map pixels from the unit")
		local x, z = self.x + 170, self.z
		check.eq("GoTo", car:GoTo(x, z), true)
		check.ok("it leaves its dock", self:WaitUntil(function() return car.layer == "ground" end, 3), car.layer)
		check.ok("and gets there", self:WaitUntil(function() return math.abs(car.x - x) < 30 and math.abs(car.z - z) < 30 end, 10), ("%d, %d away"):format(car.x - x, car.z - z))
		check.done()
	end)
end

function script:Create()
	local car, why = self:Build("@CAR@", link)
	check.ok("a drone", car, why)
end
return script
