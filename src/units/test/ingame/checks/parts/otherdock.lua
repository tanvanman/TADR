-- What checks/droneheir.lua's mothership becomes: its dock has the same place, and takes another type.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "ARMFIG" }, range = 400 } }

function script:Became()
	self:Sleep(1)
	local rider = self:UnitOn("turret1")
	check.ok("it is aboard still", rider and rider.layer == "carried")
	check.eq("as an aircraft that is carried", rider and rider.role, "aircraft")
	check.eq("the new unit carries it", rider and rider.host, self)
	check.eq("and has no drone", #Game.Units{ host = self, role = "drone" }, 0)
	check.fails("nor does it take a drone's order", "not a drone", function() return assert(rider:GoTo(self.x + 100, self.z)) end)
	local hull, full = self.health, rider and rider.health
	check.ok("its carrier takes the shots at it", self:WaitUntil(function() return self.health < hull end, 18), self.health)
	check.eq("and it takes none", rider and rider.health, full)
	check.done()
end
return script
