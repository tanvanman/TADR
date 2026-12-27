-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- seconds: 20
-- loaded: 7 its two drones are hers again, one aboard and one at its orders
-- Drones in a saved game: one is out on a patrol and one docked as the game is saved.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 400 }
local turret1, turret2 = TA.Pieces("turret1", "turret2")

function script:DroneDocked(drone, piece) self.docked = piece end
function script:Create()
	TA.Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	self.out, self.home = self:Build("@BIRD@", turret1).unit, self:Build("@BIRD@", turret2).unit
	TA.WaitUntil(function() return #self:Jobs() == 0 end, 10)
	local x, _, z = self:Position()
	check.eq("a patrol", self.out:Patrol({ { x - 150, z }, { x + 150, z } }), true)
	TA.Sleep(3)
	check.eq("is under way", self.out:Layer(), "air")
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		TA.Sleep(0.5)
		check.eq("two drones", #self:Drones(), 2)
		check.eq("one is out", self.out:Layer(), "air")
		check.eq("one is aboard", self.home:Layer(), "carried")
		local x = self:Position()
		local west, east = false, false
		TA.WaitUntil(function()
			local bx = self.out:Position()
			west, east = west or bx and bx < x - 80, east or bx and bx > x + 80
			return west and east
		end, 12)
		check.ok("the patrol goes on", west and east, tostring(west) .. " " .. tostring(east))
		check.eq("Dock", self.out:Dock(turret1), true)
		check.ok("it docks", TA.WaitUntil(function() return self.docked == turret1 end, 12))
		check.eq("both aboard", #self:Carried(), 2)
		check.done()
	end)
end
return script
