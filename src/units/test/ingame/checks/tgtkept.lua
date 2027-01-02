-- carrier: ARMTHOVR
-- loaded: 4 what SetTargetable and SetHealthBar changed holds in a loaded game
-- set: Builder=1 WorkerTime=3000
-- builds: ARMSTUMP
-- seconds: 6
-- An extension's settings in a saved game: the calls work in play, and in the loaded game the
-- turret is there and they work on. What is in force is read in host_test.c.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "ARMSTUMP" } } }

local function run(self)
	local gun = self:UnitOn("turret1")
	check.eq("SetTargetable", gun:SetTargetable(true), true)
	check.eq("SetHealthBar", gun:SetHealthBar(false), true)
	check.ok("the turret stands", gun and gun.role == "extension" and gun.progress == 1, tostring(gun) .. " " .. tostring(gun and gun.role))
	check.eq("whole", gun and gun.health, gun and gun.maxHealth)
end

function script:Create()
	self:Sleep(0.5)                           -- in a loaded game Create runs too, and self is back after it
	if self.saved then return end
	self:Build("ARMSTUMP", "turret1")
	self:WaitUntil(function() return self:UnitOn("turret1").progress == 1 end, 5)
	run(self)
	self.saved = true
	check.done()
end

function script:Loaded()
	self:Sleep(1)
	run(self)
	check.done()
end
