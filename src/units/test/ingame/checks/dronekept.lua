-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 20
-- loaded: 7 its two drones are hers again, one aboard and one at its orders
-- Drones in a saved game: one is out on a patrol and one docked as the game is saved.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 400 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }
local turret1, turret2 = Game.Pieces("turret1", "turret2")

function script:UnitArrived(drone, hardpoint) self.docked = hardpoint end
function script:Create()
	self:Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	self.out, self.home = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	self:WaitUntil(function() return #check.builds(self) == 0 end, 10)
	local x, z = self.x, self.z
	check.eq("a patrol", self.out:Patrol({ { x - 150, z }, { x + 150, z } }), true)
	self:Sleep(3)
	check.eq("is under way", self.out.layer, "air")
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.5)
		check.eq("two drones", #Game.Units{ host = self, role = "drone" }, 2)
		check.eq("one is out", self.out.layer, "air")
		check.eq("one is aboard", self.home.layer, "carried")
		local x = self.x
		local west, east = false, false
		self:WaitUntil(function()
			local bx = self.out.x
			west, east = west or bx and bx < x - 80, east or bx and bx > x + 80
			return west and east
		end, 12)
		check.ok("the patrol goes on", west and east, tostring(west) .. " " .. tostring(east))
		check.eq("Dock", self.out:Dock(turret1), true)
		check.ok("it docks", self:WaitUntil(function() return self.docked == "turret1" end, 12))
		check.ok("both aboard", self.out.layer == "carried" and self.home.layer == "carried")
		check.done()
	end)
end
return script
