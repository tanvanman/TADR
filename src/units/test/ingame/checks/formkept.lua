-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 FireStandOrders=1 StandingFireOrder=0
-- builds: @BIRD@ @GUN@
-- part: BIRD ARMBRAWL bird.lua BuildTime=3000 BuildCostEnergy=100
-- part: GUN ARMSTUMP gun.lua BuildTime=3000 BuildCostEnergy=100
-- part: AIRC ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=90 Builder=1 WorkerTime=30000 Amphibious=1
-- seconds: 26
-- loaded: 11 a unit saved in another form runs its own script again, with its drones and its turret, and changes back
-- script.forms with a turret and two drones aboard, one of them out; then the same out of a saved game.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK, link = { holds = "extension", takes = { "@GUN@" } } }
script.forms = { sea = { unit = "@SELF@", seconds = 1.5 }, air = { unit = "@AIRC@" } }
local turret1, turret2, link = Game.Pieces("turret1", "turret2", "link")

function script:UnitArrived(unit, hardpoint) self.docked = hardpoint end
function script:UnitLost() self.lost = true end
function script:Message(from, name) if name == "mounted" then self.told = (self.told or 0) + 1 end end

local function aboard(self, when)
	check.eq(when .. ": two drones", #Game.Units{ host = self, role = "drone" }, 2)
	check.eq(when .. ": the turret", check.extensions(self), 1)
	check.eq(when .. ": one drone aboard", self.home.layer, "carried")
	check.ok(when .. ": nothing was lost", not self.lost)
end

function script:Create()
	self:Sleep(0.1)
	if self.wasLoaded then return end
	self.out, self.home = self:Build("@BIRD@", turret1), self:Build("@BIRD@", turret2)
	self:Build("@GUN@", link)
	self:WaitUntil(function() return #check.builds(self) == 0 end, 10)
	local x, z = self.x, self.z
	check.eq("a patrol", self.out:Patrol({ { x - 150, z }, { x + 150, z } }), true)
	aboard(self, "before")
	check.eq("air", self:Become("air"), self)
	self:Sleep(4)
	check.eq("it flies", self.layer, "air")
	aboard(self, "in the air")
	local drone = self.home
	check.near("the drone aboard is up there too", drone.y, self.y, 40)
	check.eq("its patrol goes on", self.out.layer, "air")
	check.eq("no one is told anew", self.told, 1)
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.5)
		check.eq("it is still the other unit", self.name, "@AIRC@")
		aboard(self, "loaded")
		local got, why = self:Become("sea")
		local near = {}
		for _, unit in ipairs(Game.Units{ near = self, within = 90 }) do near[#near + 1] = ("%s %s %d %d"):format(unit.name, unit.layer, unit.x, unit.z) end
		check.ok("sea", got == self, ("%s, at %d %d, with %s"):format(tostring(why), self.x, self.z, table.concat(near, "; ")))
		self:Sleep(3)
		check.eq("on the ground again", self.layer, "ground")
		aboard(self, "back")
		check.done()
	end)
end
return script
